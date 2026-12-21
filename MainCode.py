#!/usr/bin/python3

import serial            # Python module to communicate with the Teensy serial
import time              # Python time module
import os                # Python operating system module (mkdir, rm, ...)
import datetime          # Python date and time module for time purpose
import collections       # Python advanced data type [for analog buffer]
import subprocess        # Python subprocess to execute bash commands
import ntplib            # Python Network Time Protocol (NTP)
import smtplib           # Python SMTP for sending email to users
import base64            # Python base64 data encodings
import email.mime.text   # Python Multipurpose Internet Mail Extensions (MIME)
import netifaces         # Python module to find device IP address
import random            # Python random number module
import re                # Python regular expression module
import signal            # Python signal module [e.g., exit signal]
import select            # wait for Teensy serial data without busy-polling
from PIL import Image, ImageDraw, ImageFont  # Python Image module [change background]
import shutil            # To be used to create a copy of the AutoTrainerModular folder
import boxHealth         # health-check crons (camera restart, alerts, taskbar) -- see boxHealth.py

RPI = True  # is this program running on an RPI
DEBUG_MONITOR = False  # serial monitor for experimenting
CONSOLE_LOG = True  # print log messages to terminal output
ADD_CRON = True  # automate convertAndTransfer.py, removes all currently active crons
USB_BREAK_WAIT_TIME = 3  # (seconds)
BAUDRATE = 1000000  # apparently redundant with Teensy 4.1s
SINGLE_LINE_QUEUE = False

# Teensy's HouseKeeping() sends a heartbeat (event 97) at least once per hour
# even with no trial activity (see GeneralFunctions.h). If MainCode.py sees
# NO bytes at all for longer than this, the serial connection is treated as
# dead and force-reconnected -- this is what catches a USB re-enumeration
# (e.g. after a power brownout) that doesn't raise an OSError on the old file
# handle, so ser.inWaiting() just silently returns 0 forever instead of
# erroring. Kept well above 3600s so a slightly late heartbeat never
# false-triggers a reconnect mid-session.
SERIAL_STALE_TIMEOUT = 90 * 60  # (seconds)

# If the Teensy crashes and restarts (or loses power), it drops off USB and
# comes back as a NEW device. The old port still reports is_open == True, but
# every read on it fails with OSError [Errno 5] (EIO) -- forever. A single
# OSError on an open port is still treated as transient; if they continue for
# this long with no successful read in between, the port is treated as dead
# and reconnected. Before this, MainCode retried the dead port ~2000x/s and
# never reconnected: Pd (Box_A04) lost ~36 h this way after a Teensy crash on
# 2026-12-09 21:26 (and ~5 h after one at 05:27 the same day).
SERIAL_DEAD_AFTER = 10  # (seconds)
# How long to keep looking for the re-enumerated Teensy in that case. Longer
# than USB_BREAK_WAIT_TIME because a crashed Teensy can take a few seconds to
# reboot and come back; nothing is lost while waiting (a restarted Teensy
# sits in setup() until it gets the time-sync message below).
SERIAL_DEAD_RECONNECT_WAIT = 60  # (seconds)

# ---- Pre-session clock sync ----
# In addition to the once-daily TimeSync_Time re-sync, also re-sync clocks
# shortly before every Training alarm in SetInitialAlarms.h, so drift
# between the Teensy, Master Pi, and Slave Pi clocks stays bounded to a few
# hours instead of up to a full day. Confirmed via real pilot data
# (.dat/.events comparison) that clocks left alone for hours between syncs
# can diverge by 10+ seconds -- directly visible as misalignment between
# recorded video and press events.
#
# Three independently-toggleable steps, run in this order every time this
# fires (steps 2/3 relay MASTER's own local clock -- if step 1 is enabled
# they pick up its correction; if step 1 is disabled they just relay
# whatever Master's clock already happens to be, i.e. "match Master" but
# not necessarily "match true time"):
#   1. NTP_SYNC_BEFORE_EACH_SESSION: Master queries a real NTP server and
#      corrects its own local clock (see syncRPiTime()).
#   2. SYNC_TEENSY_WITH_MASTER_CLOCK: relay Master's local clock to the
#      Teensy over serial -- same mechanism as the daily TimeSync_Time
#      resync, always relay-only here (see syncTimeNTP(useNTP=False)).
#   3. SYNC_SLAVE_PI_WITH_MASTER_CLOCK: relay Master's local clock to the
#      Slave Pi over SSH (see syncSlavePiClock()). Requires sshpass
#      installed on Master and a Camera_N entry in userInfo.in whose
#      camInfoX.in has Camera_Type = Slave.
#
# To disable the whole feature, set PRE_SESSION_SYNC_ENABLED = False --
# everything else below is gated on it.
PRE_SESSION_SYNC_ENABLED = True
PRE_SESSION_SYNC_LEAD_MIN = 5  # minutes before each Training alarm to run the sync sequence
PRE_SESSION_SYNC_ALARMS_FILE = 'SetInitialAlarms.h'

NTP_SYNC_BEFORE_EACH_SESSION = True
SYNC_TEENSY_WITH_MASTER_CLOCK = True
SYNC_SLAVE_PI_WITH_MASTER_CLOCK = True


if RPI:
    import RPi.GPIO as GPIO  # Python RPi GPIO utility


class safeExit:
    """
    Class to exit the program safely.
    """

    exitStatus = False

    def __init__(self):
        signal.signal(signal.SIGINT, self.exitNow)
        signal.signal(signal.SIGTERM, self.exitNow)

    def exitNow(self, signum, frame):
        """
        Function to exit the program.
        """

        self.exitStatus = True


def writeLog(msg):
    msg = "%s:\n%s\n%s\n" % (getTimeFormat(), msg.strip(), "-" * 40)
    writeLog.file.write(msg)
    writeLog.file.flush()

    if CONSOLE_LOG:
        print()
        print(msg, end="")


def getTimeFormat():
    """
    Get the current time format in YYYY-MM-DD HH-MM-SS.
    """

    now = datetime.datetime.now()
    timeFormat = now.strftime('%Y-%m-%d-%H-%M-%S')
    return timeFormat


def backupCodeFolder(subject_name):
    """
    Create a timestamped backup of the AutoTrainerModular folder inside
    /home/pi/codes_run/, excluding .dat, .elog, .log, .an files and the
    CtLogs folder. convertAndTransfer.py syncs everything under
    /home/pi/codes_run/ to the NAS and deletes it locally once transferred.
    """
    src_dir = "/home/pi/AutoTrainerModular"
    timestamp = getTimeFormat()
    dst_dir = "/home/pi/codes_run/AutoTrainerModular_" + subject_name + "_" + timestamp

    def ignore_func(dir, files):
        ignore_list = []
        for f in files:
            if f.endswith('.dat') or f.endswith('.elog') or f == 'CtLogs' or f.endswith('.log') or f.endswith('.an'):
                ignore_list.append(f)
        return ignore_list

    try:
        shutil.copytree(src_dir, dst_dir, ignore=ignore_func)
        print("   ... Backup of Teensy upload folder created")
    except Exception as e:
        print("   ... Failed to create backup: " + str(e))


def syncRPiTime(userConfig, abortOnFailure=True):
    """
    Function to sync system time with NTP.

    abortOnFailure: True (default, preserves the original one-time-startup
    behaviour) ends the program on failure -- appropriate there, since an
    unsynced clock shouldn't be allowed to start an experiment at all. Pass
    False for periodic pre-session calls (see PRE_SESSION_SYNC_* above),
    where a transient NTP hiccup should not kill an already-running
    experiment.
    """

    try:
        response = getNtpRequest(userConfig["NTPServer"])
        os.system('echo 3 | sudo date ' + time.strftime('%m%d%H%M%Y.%S', time.localtime(response.tx_time)) + '>/dev/null 2>&1')
        print('   ... RPi Date & Time Synced with ' + userConfig['NTPServer'] + ': ' + getTimeFormat())
        return True
    except Exception as e:
        print('   ... * EXCEPTION HAPPENED.')
        print('   ... * System time sync with NTP server failed.')
        print('   ... * Check network connection.')
        print('   ... * Error : %s: %s \n' % ((e.__class__, e)))
        if abortOnFailure:
            exit('   ... * Exiting the program.')
        return False


def getSlaveCameraIP(userConfig):
    """
    Find this box's Slave camera Pi's IP address, by checking each Camera_N
    entry in userInfo.in (e.g. "Camera_2 = [10.36.22.139 ; camInfoS.in]")
    and reading that camInfoX.in file's own Camera_Type -- mirrors the
    matching logic in RemoteJobSubmission.py's getCamDic() and
    convertAndTransfer.py's findOwnCameraConfig(), just looking for "Slave"
    specifically instead of matching by IP. Returns None if no Slave camera
    is configured (e.g. single-camera boxes) or none of the referenced
    camInfoX.in files can be read -- callers should treat that as "nothing
    to sync", not an error.
    """

    for key in userConfig:
        if key.lower().startswith('camera_') and key[-1:].isdigit():
            raw = userConfig[key].strip()
            if raw.startswith('[') and raw.endswith(']'):
                raw = raw[1:-1]
            parts = [p.strip() for p in raw.split(';')]
            if len(parts) == 2:
                ip, camInfoFile = parts
                try:
                    camConfig = getUserConfig(camInfoFile, '=')
                except IOError:
                    continue
                if camConfig.get('Camera_Type', '').lower() == 'slave':
                    return ip

    return None


def syncSlavePiClock(userConfig):
    """
    Relay Master's current local clock to the Slave Pi over SSH, mirroring
    syncTimeNTP()'s relay-to-Teensy step but over SSH instead of serial.
    Uses the same RPi_ID/RPi_Pass credentials RemoteJobSubmission.py already
    uses to reach every Pi (base64-double-encoded, same decode as there),
    and the same sshpass-based mechanism PiCamMain_picamera2.py's own
    Slave-side syncTimeFromMaster() uses in the other direction.

    Returns True on success, False on a REAL failure (Slave configured but
    unreachable, sshpass missing, bad credentials, etc.), or None if no
    Slave camera is configured at all in userInfo.in. Callers should treat
    None as "nothing to do here", not a failure -- a single-camera box has
    no Slave to sync, so that's not an error condition and shouldn't be
    logged/emailed as one every single pre-session cycle. Never raises, so
    a Slave that's offline or unconfigured can't take down Master's own
    session -- see SYNC_SLAVE_PI_WITH_MASTER_CLOCK above to disable this
    step outright on a box with no Slave camera.
    """

    slaveIP = getSlaveCameraIP(userConfig)
    if not slaveIP:
        writeLog("Info...No Slave Pi mentioned in userInfo.in (no Camera_N entry has Camera_Type = Slave) -- "
                  "skipping Slave clock sync.")
        return None

    try:
        sshUser = userConfig['RPi_ID']
        sshPass = base64.b64decode(base64.b64decode(userConfig['RPi_Pass'])).decode()
        dateArg = time.strftime('%m%d%H%M%Y.%S', time.localtime(time.time()))
        cmd = ("sshpass -p '%s' ssh -o ConnectTimeout=5 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null "
               "%s@%s \"echo 3 | sudo date %s\"" % (sshPass, sshUser, slaveIP, dateArg))
        # capture_output=True/text=True (Python 3.7+) aren't available here --
        # Master runs Python 3.5.3. stdout/stderr=PIPE + universal_newlines
        # is the equivalent that's worked since Python 3.0.
        result = subprocess.run(cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                 universal_newlines=True, timeout=10)

        if result.returncode == 0:
            print('   ... Slave Pi (' + slaveIP + ') clock synced with Master clock: ' + getTimeFormat())
            return True
        else:
            writeLog("Error:\nSlave Pi time sync failed (rc=%d): %s" % (result.returncode, result.stderr))
            return False

    except Exception as e:
        writeLog("Error:\nSlave Pi time sync failed: %s" % e)
        return False


def getUserConfig(fileName, splitterChar):
    """
    Function to read the user configuration file as a directory.
    """

    userConfig = {}

    with open(fileName) as configFile:
        for eachLine in configFile:
            eachLine = eachLine.split("#")[0].strip()

            if '=' in eachLine:
                (settingName, settingValue) = eachLine.split(splitterChar)
                settingName = settingName.strip()
                settingValue = settingValue.strip()
                userConfig[settingName] = settingValue
    return userConfig


def getAnglePressConfig(fileName, splitterChar):
    """
    Function to read the user configuration file as a directory.
    """
    anglePressConfig = {}
    with open(fileName) as configFile:
        for eachLine in configFile:
            if '=' in eachLine:
                (settingName, settingValue) = eachLine.split(splitterChar)
                settingName = settingName.split(',')[1]
                settingName = settingName.strip()
                settingValue = settingValue.strip()
                anglePressConfig[settingName] = settingValue
    return anglePressConfig


def compileUploadTeensy(userConfig):
    """
    Function to compile and upload Teensy code using Python subprocess module
    """

    if userConfig['Reset_Teensy_Build'].lower() == 'true':
        if os.path.exists('Build/'):
            subprocess.call(['rm', '-rf', 'Build/'])

    if not os.path.exists('/home/pi/Build/'):
        print('   ... Creating a new build directory.')
        subprocess.call(['mkdir', 'Build/'])

    print('   ... Killing the previous Teensy process if running.')
    subprocess.call(['pkill', 'teensy'])

    compileCmd = "arduino-cli compile AutoTrainerModular.ino \
                  --fqbn teensy:avr:teensy41 \
                  --output-dir Build"

    uploadCmd = "teensy_loader_cli -w Build/AutoTrainerModular.ino.hex --mcu=TEENSY41 -sv"

    try:
        # Run bash script without showing Teensy graphical window by xvfb-run
        print('   ... Compiling and uploading the *.ino file.')

        subClient = subprocess.Popen("((echo COMPILING ; %s) || (echo FAILED TO COMPILE ; exit 1)) \
                                     && ((echo UPLOADING ; %s || %s || %s) || echo FAILED TO UPLOAD)" %
                                     (compileCmd, uploadCmd, uploadCmd, uploadCmd),
                                     shell=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)

        subOutput, subError = subClient.communicate()
        subOutput = subOutput.decode("utf-8")
        subError = subError.decode("utf-8")

        if ("FAILED" in subOutput) or ("FAILED" in subError):
            raise Exception('Error in uploading Teensy code.')

        print('   ... Program uploaded to Teensy board successfully.')

    except Exception as e:
        print('   ... * EXCEPTION HAPPENED.')
        print('   ... * Teensy code failed compilation or upload processes.')
        print('   ... * Check Teensy code and serial port & run the program.')
        print('   ... * Error : %s: %s \n' % ((e.__class__, e)))
        exit('   ... * Exiting the program.')

    finally:
        print('   ... Arduino compiler output:')
        print('   ... ========================')
        for line in subOutput.splitlines() + subError.splitlines():
            print(''.join(['   ... ', line]))
        print('   ... ========================')


def getOpenPort(*args):
    """
    Function to get a working serial port (Teensy or Hardware Serial)
    """

    def portIsOpen(portName):
        """
        Function to check if a serial port is available
        """

        try:
            ser = serial.Serial(port=portName)
            return True
        except:
            return False

    timeRecordSerial = time.time()

    while True:
        for arg in args:
            if portIsOpen(arg):
                return arg

        if (time.time() - timeRecordSerial > 10):
            print('   ... * EXCEPTION HAPPENED.')
            print('   ... * Serial ports ', args, 'are not open.')
            print('   ... * Try < dmesg | grep tty* > in Linux shell.')
            print('   ... * Check serial and USB connections.')
            exit('   ... * Error: exiting the program.')

        time.sleep(1.0/10000.0)


def getSerialConnection(bRate, *args):
    """
    Function to create and return a serial connection to Teensy
    """

    # ser = serial.Serial(
    #     port=getOpenPort(*args),
    #     baudrate=bRate,
    #     bytesize=8,
    #     parity=serial.PARITY_NONE,
    #     stopbits=serial.STOPBITS_ONE,
    #     timeout=30
    # )

    ser = serial.Serial(
        port = getOpenPort(*args),
        baudrate = bRate,
        timeout = 30
    )

    print("   ... Connection established: %s" % ser.name)

    return ser


def checkSerialConnection(ser):
    """
    Function to check a serial connection.
    """

    if not ser.isOpen():
        print('   ... The ' + ser.port + ' is NOT open. Re-submit the job.')
        return False
    else:
        print('   ... The serial port ' + ser.port + ' is open and ready.')
        return True


def reconnectSerial(ser, waitTime=USB_BREAK_WAIT_TIME):
    """
    Function to close a (possibly dead) serial connection and re-open it via
    the stable /dev/serial/by-id path, retrying for up to waitTime seconds
    (default USB_BREAK_WAIT_TIME). Returns (newSer, attempts, timeTaken).
    Raises IOError if it never reconnects in that window.
    """

    try:
        ser.close()
    except:
        pass

    start = time.time()
    connected = False
    attempts = 0

    while (time.time() - start < waitTime) and not connected:
        try:
            attempts += 1
            ser = getSerialConnection(BAUDRATE, os.path.join("/dev/serial/by-id", os.listdir("/dev/serial/by-id")[0]))
            connected = True

        except:
            time.sleep(0.2)  # device not back yet; don't spin the CPU while waiting
            continue

    if not connected:
        raise IOError("Failed to reconnect to Teensy serial port after %d attempt(s)" % attempts)

    return ser, attempts, time.time() - start


def resyncTeensyAfterReconnect(ser, userConfig):
    """
    Send the Teensy a time-sync message right after a reconnect. If the
    Teensy restarted (crash, power loss), its setup() blocks in
    SyncInitialTime() until it gets one -- with no sessions, no data -- just
    as at program startup, where syncTimeNTP() is called right after the port
    is opened. If it did not restart, an extra sync is harmless (same handler
    as the daily and pre-session re-syncs). Never raises.
    """
    time.sleep(0.5)  # let the Teensy see the port open and reach SyncInitialTime()
    try:
        synced = syncTimeNTP(ser, userConfig, abortOnFailure=False)
        writeLog("Info...time sync sent to Teensy after reconnect (%s)" % (
            "NTP" if synced else "RPi clock or send failed -- see console"))
    except Exception as e:
        writeLog("Error:\ntime sync after reconnect failed: %s" % e)


def syncTimeNTP(ser, userConfig, msgFileN=None, abortOnFailure=True, useNTP=True):
    """
    Function to sync Teensy date/time, either with real Network Time
    Protocol (NTP) or by relaying the RPi's own local clock.

    useNTP=True (default): fetch time from userConfig['NTPServer'], falling
    back to the RPi's local clock if the NTP request fails -- this is the
    original behaviour, used for the startup sync and the once-daily
    TimeSync_Time resync.
    useNTP=False: skip the NTP request entirely and send the RPi's current
    local clock straight to the Teensy. Used for the pre-session resync
    (see PRE_SESSION_SYNC_* above) as the SYNC_TEENSY_WITH_MASTER_CLOCK
    step, which always relays Master's local clock rather than querying NTP
    itself -- if a fresh NTP fetch is wanted before a session, that's what
    NTP_SYNC_BEFORE_EACH_SESSION (which corrects Master's own clock first,
    via syncRPiTime()) is for.

    Returns True if the Teensy was synced using a real NTP response, False if
    it used the RPi's own local clock (either because useNTP=False, or
    because NTP was requested but unreachable).

    abortOnFailure: if True (the default, used for the one-time sync at
    program startup), a total failure sets exitInst.exitStatus so the
    program stops before an experiment ever starts with an unsynced clock.
    Pass False for periodic re-syncs during an already-running experiment
    (see TimeSync_Time in userInfo.in) so a transient sync hiccup mid-session
    logs/emails instead of killing an active experiment.
    """

    # Find time offset between current and UTC time zone in sec
    TimeDiffUTC = -time.timezone

    # Apply Daylight Saving
    # DSTInfo = getDSTInfo('DST.dat')
    # if dstStatus(datetime.datetime.now(), DSTInfo):
    #    TimeDiffUTC += 3600

    syncedWithNTP = False

    # Get the time from NTPServer (or skip straight to the RPi's own clock)
    try:
        if useNTP:
            try:
                response = getNtpRequest(userConfig["NTPServer"])
                timeT = 'T' + str(response.tx_time + TimeDiffUTC)
                syncedWithNTP = True
                print('   ... Teensy date and time synced with ' + userConfig['NTPServer'])

            except Exception as e:
                print(e)
                print("   ... Failed to sync time with NTP server, syncing with device time")
                timeT = "T" + str(int(time.time()) + TimeDiffUTC)
        else:
            timeT = "T" + str(int(time.time()) + TimeDiffUTC)
            print("   ... Teensy date and time synced with RPi's local clock (NTP skipped)")

        # Trailing delimiter is required, not cosmetic: the Teensy's
        # serialEvent() (GeneralFunctions.h) reads this value with
        # Serial.parseInt(), which only knows the number is complete when it
        # sees a non-digit byte -- otherwise it blocks for Arduino's default
        # 1000ms Stream timeout (Serial.setTimeout() is never called
        # anywhere in the firmware) before calling setTime(), by which point
        # the value it applies is already ~1s stale. The NTP-success branch
        # above accidentally dodges this (response.tx_time is a float, so
        # its string has a '.' the parser stops on), but the useNTP=False
        # branches (int(time.time()), no decimal point) do not -- and that's
        # exactly the path the pre-alarm resync uses every single session.
        # Confirmed via real pilot data: a consistent ~2s Teensy/Master gap
        # at the start of every session.
        timeT = timeT + '\n'
        timeT = bytes(timeT, encoding="utf-8")
        ser.write(timeT)
        if msgFileN:
            msgList = ['Info: syncTimeNTP', 'RPi Time: '+getTimeFormat(),
                       'NTP Time: '+timeT.replace('T', ''),
                       'NTP to Local: '+time.strftime('%Y-%m-%d %H:%M:%S', time.localtime(float(response.tx_time)))]
        elif syncedWithNTP:
            print('   ... Teensy date and time synced with ' + userConfig['NTPServer'])

    except Exception as e:
        if msgFileN:
            msgList = ['Error:',
                       'EXCEPTION HAPPENED.',
                       'The program could not sync Teensy time with NTP time server.',
                       'Check the internet connection and re-run the program.',
                       'Error : %s: %s \n' % ((e.__class__, e))]
        else:
            print('   ... * EXCEPTION HAPPENED.')
            print('   ... * The program could not sync Teensy time with NTP time server.')
            print('   ... * Check the internet connection and re-run the program.')
            print('   ... * Error : %s: %s \n' % ((e.__class__, e)))
            if abortOnFailure:
                exitInst.exitStatus = True
        return False

    return syncedWithNTP


def getTrainingAlarmStartTimes(fileName):
    """
    Parse SetDailyAlarms(H, M, S, Training, ...) start times out of the
    Teensy alarm header (SetInitialAlarms.h by default), the same way
    PiCamMain.py's PiCameraObject.setRecordSched() already parses this same
    file to build the camera's recording windows -- so the Pi knows every
    Training session's start time without hand-duplicating the schedule.
    Only used by the PRE_SESSION_SYNC_* feature above; returns [] (a safe
    no-op for the caller) if the file is missing or has no Training alarms.
    """

    times = []

    try:
        with open(fileName) as f:
            lines = f.readlines()
    except IOError:
        writeLog("Error:\nPre-alarm sync: could not read %s" % fileName)
        return times

    for line in lines:
        stripped = line.strip()
        if ('Training' in line and 'SetDailyAlarms' in line and
                not stripped.startswith('//') and not stripped.startswith('/*')):
            args = line[line.find('(') + 1: line.find(')')].split(',')
            h, m, s = (int(a) for a in args[:3])
            times.append(datetime.time(h, m, s))

    return times


def getNextPreAlarmSyncTimes(alarmTimes, leadMinutes):
    """
    For each Training alarm time-of-day, return the next datetime that is
    leadMinutes before that alarm fires (today if that's still ahead of now,
    otherwise tomorrow). One entry per alarm, sorted soonest-first; the
    caller re-arms whichever entry fires by adding another day to it (see
    the PRE_SESSION_SYNC_ENABLED check in parseData()'s main loop).
    """

    now = datetime.datetime.now()
    lead = datetime.timedelta(minutes=leadMinutes)
    nextSyncs = []

    for t in alarmTimes:
        candidate = datetime.datetime.combine(now.date(), t) - lead
        if candidate <= now:
            candidate += datetime.timedelta(days=1)
        nextSyncs.append(candidate)

    return sorted(nextSyncs)


def sendEmail(errorMessage, userConfig, emailSubject=None):
    """
    Function to send customized emails to users.
    """

    if userConfig['Enable_Email'].lower() == 'true':
        recipientName = userConfig['Name']
        recipientEmail = userConfig['Email']
        emailUser = userConfig['WD_Email']
        # WD_Pass may be absent or blank (a local relay that needs no auth --
        # see userInfo.in's WD_SMTP). In that case leave emailPass empty and
        # skip the login below rather than failing to send.
        rawCred = userConfig.get('WD_Pass', '')
        tmpCred = rawCred.split('|||')
        emailPass = ''

        # Check if there are two components (count and encoded password)
        if len(tmpCred) == 2:
            count = int(tmpCred[0])
            encoded_password = tmpCred[1].encode()  # Convert to bytes

            for i in range(int(tmpCred[0])):
                encoded_password = base64.b64decode(encoded_password)
            emailPass = encoded_password.decode()  # Convert back to string if needed

        elif rawCred.strip():
            writeLog('...Invalid WD_Pass format')

        ipAddress = netifaces.ifaddresses('eth0')[netifaces.AF_INET][0]['addr']

        sent_from = emailUser
        to = [recipientEmail]

        if emailSubject is None:
            subject = 'Issue with experiment in box: ' + userConfig['Box_Name']
        else:
            subject = emailSubject + ' in box: ' + userConfig['Box_Name']

        body = ''.join(['Hello ', recipientName, ',\n\n',
                        'There is an issue with your experiment.\n\n',
                        'The error message:\n\n', errorMessage, '\n\n',
                        'Please check your box as soon as possible.\n\n',
                        'Date and Time: ', getTimeFormat(), '\n\n',
                        'The IP address: ', ipAddress, '\n\n',
                        '-RPi Watchdog'])

        try:
            msg = email.mime.text.MIMEText(body)
            msg['Subject'] = subject
            msg['From'] = emailUser
            msg['To'] = recipientEmail

            smtpAddress = userConfig['WD_SMTP'].lower()
            smtpPort = int(userConfig['WD_SMTP_Port'])
            if userConfig['WD_SSL'].lower() == 'true':
                # timeout: a relay that accepts but never replies must not hang MainCode
                s = smtplib.SMTP_SSL(smtpAddress, smtpPort, timeout=20)
            else:
                # timeout: a relay that accepts but never replies must not hang MainCode
                s = smtplib.SMTP(smtpAddress, smtpPort, timeout=20)

            s.ehlo()
            if emailPass:
                s.login(emailUser, emailPass)
            s.sendmail(emailUser, recipientEmail, msg.as_string())
            s.close()

            emailLog = getTimeFormat() +"\n" + '... An email sent to: ' + recipientName
            writeLog(emailLog)

        except Exception as e:
            msgList = ''.join([getTimeFormat(),
                        '...Error:',
                        ' Error happened in sending email.',
                        ' Email authentication failed.',
                        ' Error : %s: %s' % ((e.__class__, e))])
            writeLog(msgList)

def checkDailyWater(dailyWater, userConfig):
    """
    Function to check daily water and to send daily emails to users.
    """

    if dailyWater > 0:

        dailyWaterQuota = int(userConfig['Daily_Water'])
        minWaterPercentage = int(userConfig['Water_Minimum'].replace('%', ''))
        minWater = int(minWaterPercentage*1.0/100*dailyWaterQuota)

        if dailyWater < minWater:
            emailSubject = 'Low daily water consumption'
            emailText = ''.join(['Your subject consumed ',
                                 str(dailyWater), ' pulses of water.',
                                 ' It is less than ',
                                 str(minWaterPercentage),
                                 '% of daily water quota of ',
                                 str(dailyWaterQuota),
                                 ' pulses'])
            time.sleep(1*random.random())
            sendEmail(emailText, userConfig, emailSubject)

    return 0


def setupGPIO(userConfig):
    """
    Function to setup GPIO.
    """

    if not RPI:
        return

    # init RPI GPIO pins
    if 'GPIO_Pin_Type' in userConfig:
        print('   ... Writing GPIO.HIGH to Teensy reset and program pins')
        # teensyProgPin = int(userConfig['Program_Pin'])
        if userConfig['GPIO_Pin_Type'].lower() == 'bcm':
            GPIO.setmode(GPIO.BCM)
        elif userConfig['GPIO_Pin_Type'].lower() == 'board':
            GPIO.setmode(GPIO.BOARD)
        # GPIO.setup(teensyProgPin, GPIO.OUT)
        # GPIO.output(teensyProgPin, GPIO.HIGH)


def includeSMHeader(srcF, destF):
    """
    Function to include state machine header files.
    """

    with open(srcF, 'r') as f:
        dat = f.readlines()
    d = ''.join(dat)
    smList = re.findall(r'SM{1}\((\w+)\)', d)

    dat = ['/*\n',
           '  Include the header file for all state machines.\n',
           '*/\n',
           '\n',
           '#ifndef _AllStateMachineHeaders_h\n',
           '#define _AllStateMachineHeaders_h\n',
           '\n',
           '//-->[0]\n',
           '//<--[0]\n',
           '\n',
           '#endif\n']

    with open(destF, 'w') as f:
        for i, L in enumerate(dat):
            if '//-->[0]' in L:
                for sm in smList:
                    L = ''.join([L, '#include "StateMachines/', sm, 'Machine.h"\n'])
                dat[i] = L
                f.write(''.join(dat))
                break

    # Check 'SpecificFunctions.h' in StateMachines folder
    if not os.path.exists('StateMachines/SpecificFunctions.h'):
        dat = ['/*\n',
               '  This file defines specific functions shared between state machines.\n',
               '*/\n',
               '\n',
               '#ifndef _SpecificFunctions_h\n',
               '#define _SpecificFunctions_h\n',
               '\n',
               '\n',
               '\n',
               '#endif\n']

        with open('StateMachines/SpecificFunctions.h', 'w') as f:
            f.write(''.join(dat))


def changeDesktopBackground(userConfig):
    """
    Function to change desktop background
    """

    def printText(L1, L2, L3, L4, S1, S2, S3, S4, fontSpec, drwSpec):
        """
        Function to print text to image
        """

        drwSpec.text(L1, S1, font=fontSpec, fill=(255, 255, 0))
        drwSpec.text(L2, S2, font=fontSpec, fill=(255, 255, 0))
        drwSpec.text(L3, S3, font=fontSpec, fill=(255, 255, 0))
        drwSpec.text(L4, S4, font=fontSpec, fill=(255, 255, 0))


    deskW = 1920
    deskH = 1080
    imgTemplate = Image.new('RGB', (deskW, deskH), color=(64, 48, 83))

    fontSpec = ImageFont.truetype('/usr/share/fonts/truetype/freefont/FreeSans.ttf', 25)
    drwSpec = ImageDraw.Draw(imgTemplate)

    # Text to be written
    S1 = ''.join(['User: ', userConfig['Name']])
    S2 = ''.join(['IP: ', userConfig['RPi_IP']])
    S3 = ''.join(['Box: ', userConfig['Box_Name']])
    S4 = ''.join(['Subject: ', userConfig['Subject_Name']])

    # Add text to image
    for i in range(4):
        for j in range(5):
            x = 200 + i*475
            y = 70 + j*200
            printText((x, y), (x, y+30), (x, y+60), (x, y+90), S1, S2, S3, S4, fontSpec, drwSpec)

    # Save image to Desktop
    imgTemplate.save('/home/pi/backImage.jpg')
    subprocess.call(["pcmanfm", '--set-wallpaper=/home/pi/backImage.jpg'],
                    env=dict(os.environ, DISPLAY=":0.0", XAUTHORITY="/home/pi/.Xauthority"))
    print('   ... Desktop background changed.')


def sendConfigToTeensy(ser, filename):
    if os.path.exists(filename):
        with open(filename) as configFile:
            if configFile:
                for eachLine in configFile:
                    ser.write(eachLine.encode())  # Send the line to the Teensy via serial
                    ser.flush()  # Flush the serial buffer to ensure data is sent immediately
                    time.sleep(0.01)  # Add a small delay to allow Teensy to process the data
    else:
        anglePress_line = ""  # send an empty line
        ser.write(anglePress_line.encode())  # Send the line to the Teensy via serial
        ser.flush()  # Flush the serial buffer to ensure data is sent immediately
        writeLog("...angle.config file does not exist")

def parseData(ser, userConfig, anDir, bufferSize):
    if not checkSerialConnection(ser):
        writeLog("...No serial connection")
        return

    if RPI:
        changeDesktopBackground(userConfig)

    subjectName = userConfig["Subject_Name"]

    datFile = "".join([subjectName, "-", getTimeFormat(), ".dat"])
    datFile = open(datFile, "w")

    dirtyFile = "".join([subjectName, "-", getTimeFormat(), ".dirty"])
    dirtyFile = open(dirtyFile, "w")

    paramsFile = open("params", "a+")
    paramsReset = False
    paramsDict = {}

    analogFile = ""

    dailyDatFileTime = userConfig["Daily_Dat_File"]
    dailyDatFileTime = datetime.time(*[int(i) for i in dailyDatFileTime.split(":")])
    dailyDatFileTime = datetime.datetime.combine(datetime.datetime.now().date(), dailyDatFileTime)

    # ---- Periodic Teensy time re-sync (see TimeSync_Time in userInfo.in) ----
    # Defaults to the same time as Daily_Dat_File if TimeSync_Time isn't set.
    timeSyncTimeSetting = userConfig.get("TimeSync_Time", userConfig["Daily_Dat_File"])
    nextTimeSync = datetime.time(*[int(i) for i in timeSyncTimeSetting.split(":")])
    nextTimeSync = datetime.datetime.combine(datetime.datetime.now().date(), nextTimeSync)
    if nextTimeSync <= datetime.datetime.now():
        # today's sync time has already passed (e.g. job started mid-afternoon) -> schedule for tomorrow
        nextTimeSync += datetime.timedelta(days=1)
    lastSyncFailEmailDate = None  # throttles the failure email to once per day (see loop below)

    # ---- Daily origin-calibration digest (see Digest_Time in userInfo.in) ----
    # Defaults to the same time as Daily_Dat_File if Digest_Time isn't set.
    # Replaces the old per-session "E," email on every failed origin
    # calibration (mostly false positives from a rat sitting on the joystick
    # during the ~1s sampling window) with one email a day, sent
    # unconditionally -- so it also doubles as a check that the box's email
    # pipeline is still working at all. See README.md Tag 009 / CHANGELOG.md
    # (2026-09-15).
    digestTimeSetting = userConfig.get("Digest_Time", userConfig["Daily_Dat_File"])
    nextDigestTime = datetime.time(*[int(i) for i in digestTimeSetting.split(":")])
    nextDigestTime = datetime.datetime.combine(datetime.datetime.now().date(), nextDigestTime)
    if nextDigestTime <= datetime.datetime.now():
        nextDigestTime += datetime.timedelta(days=1)
    dailyOriginCalibTotal = 0   # sessions where BlinkLightsToneWaterMachine ran a calibration (K,107 or K,105)
    dailyOriginCalibFailed = 0  # of those, how many never converged within tolerance (K,105)

    # ---- Pre-session clock sync setup (comment out this block, plus the
    # matching check inside the while loop below, to fully remove the
    # feature; or just set PRE_SESSION_SYNC_ENABLED = False above to disable
    # it without removing any code) ----
    if PRE_SESSION_SYNC_ENABLED:
        trainingAlarmTimes = getTrainingAlarmStartTimes(PRE_SESSION_SYNC_ALARMS_FILE)
        nextPreSessionSyncs = getNextPreAlarmSyncTimes(trainingAlarmTimes, PRE_SESSION_SYNC_LEAD_MIN)

    createNewFileEnabled = userConfig["Create_New_File"].lower() == "true"
    anglePressConfigFile = "".join(["anglePress_", userConfig['Subject_Name'], ".config"])

    rawData = ""
    transmitQueue = []
    dailyWater = 0
    bufferCleared = False
    lastDataTime = time.time()  # last time any bytes were seen on serial -- see SERIAL_STALE_TIMEOUT
    osErrorSince = None  # start of the current run of OSErrors on an "open" port -- see SERIAL_DEAD_AFTER

    if anDir:
        analogBuffer = collections.deque(maxlen=bufferSize)

    while True:
        try:
            # ---- Time-based housekeeping -- MUST stay above the serial read ----
            # Everything after the read is gated behind "if n == 0: continue"
            # (and the OSError / decode-error / partial-chunk guards below it),
            # all of which skip the rest of this loop body whenever the Teensy
            # has sent nothing. The Teensy is silent between sessions apart from
            # a heartbeat exactly on the hour, so while these three checks lived
            # below the read they could only run when data happened to arrive:
            # a sync due at 00:55 actually fired at 01:00:00, stepping the
            # Master, Teensy and Slave clocks at the very instant the session
            # started and leaving a discontinuity at t=0 of every recording.
            # Up here they fire on schedule regardless of serial traffic, while
            # the Teensy is idle. Don't move them back below the read.
            # (Nothing in these blocks touches rawData/chunk/transmitQueue, so
            # their position has no effect on parsing.) See README Tag 008.

            # create a new .dat file everyday at time specified by "Daily_Dat_File" in userInfo.in
            if createNewFileEnabled and (datetime.datetime.now() >= dailyDatFileTime):
                datFile.flush()
                datFile.close()
                datFile = "".join([subjectName, "-", getTimeFormat(), ".dat"])
                datFile = open(datFile, "w")
                dailyDatFileTime += datetime.timedelta(days=1)
                writeLog("Info...created new datFile at: ")

            # re-sync the Teensy's clock everyday at time specified by "TimeSync_Time" in userInfo.in
            # (abortOnFailure=False: a re-sync problem mid-experiment should not end the session)
            if datetime.datetime.now() >= nextTimeSync:
                syncedWithNTP = syncTimeNTP(ser, userConfig, abortOnFailure=False)
                nextTimeSync += datetime.timedelta(days=1)

                if syncedWithNTP:
                    writeLog("Info...Daily Teensy time re-sync succeeded.")
                else:
                    writeLog("Error:\nDaily Teensy time re-sync failed or fell back to the RPi's local clock.")
                    today = datetime.date.today()
                    if lastSyncFailEmailDate != today:
                        # only one "sync failed" email per day, no matter how this gets retried
                        lastSyncFailEmailDate = today
                        try:
                            sendEmail("Daily Teensy time re-sync failed or fell back to the RPi's own "
                                      "local clock instead of true NTP time. Check the box's internet "
                                      "connection. (This email is sent at most once per day.)",
                                      userConfig, 'Teensy time sync failed')
                        except:
                            writeLog("Error:\nUnable to send time-sync-failure email")

            # Re-sync clocks shortly before each Training alarm (see
            # PRE_SESSION_SYNC_* above) -- in addition to, not instead of,
            # the once-daily TimeSync_Time resync above, so drift stays
            # bounded to a few hours instead of up to a full day. Comment
            # out this block (and its setup above) to remove the feature
            # entirely, or just set PRE_SESSION_SYNC_ENABLED = False.
            if PRE_SESSION_SYNC_ENABLED and nextPreSessionSyncs and datetime.datetime.now() >= nextPreSessionSyncs[0]:
                nextPreSessionSyncs[0] += datetime.timedelta(days=1)
                nextPreSessionSyncs.sort()

                stepFailed = False

                # Step 1: Master's own clock from real NTP.
                if NTP_SYNC_BEFORE_EACH_SESSION:
                    if not syncRPiTime(userConfig, abortOnFailure=False):
                        stepFailed = True

                # Step 2: relay Master's (now possibly NTP-corrected) local
                # clock to the Teensy. Always relay-mode (useNTP=False)
                # here -- a fresh NTP fetch, if wanted, already happened in
                # step 1; querying it again independently here would risk
                # Teensy and Master landing on two slightly different NTP
                # round-trips instead of the identical value.
                if SYNC_TEENSY_WITH_MASTER_CLOCK:
                    syncTimeNTP(ser, userConfig, abortOnFailure=False, useNTP=False)

                # Step 3: relay Master's local clock to the Slave Pi.
                # syncSlavePiClock() returns None (not False) if no Slave
                # camera is configured at all -- that's not a failure, so it
                # must not set stepFailed (a single-camera box would
                # otherwise get a spurious "sync failed" email every day).
                if SYNC_SLAVE_PI_WITH_MASTER_CLOCK:
                    if syncSlavePiClock(userConfig) is False:
                        stepFailed = True

                if not stepFailed:
                    writeLog("Info...Pre-session clock sync succeeded.")
                else:
                    writeLog("Error:\nPre-session clock sync had at least one failed step -- see log above.")
                    today = datetime.date.today()
                    if lastSyncFailEmailDate != today:
                        # shares the same once-per-day throttle as the daily resync's failure email above
                        lastSyncFailEmailDate = today
                        try:
                            sendEmail("A pre-session clock sync had at least one failed step (NTP query, "
                                      "Teensy relay, or Slave Pi relay). Check the box's network connection "
                                      "and this Pi's log for details. (This email is sent at most once per day.)",
                                      userConfig, 'Pre-session clock sync failed')
                        except:
                            writeLog("Error:\nUnable to send time-sync-failure email")

            # Daily origin-calibration digest -- sent unconditionally (even 0
            # of 0), so a missing digest itself signals a dead email pipeline
            # or a dead box, not just "no origin problems today". See
            # README.md Tag 009 / CHANGELOG.md (2026-09-15).
            if datetime.datetime.now() >= nextDigestTime:
                nextDigestTime += datetime.timedelta(days=1)
                try:
                    sendEmail("%d of %d sessions today had an origin difference beyond the "
                              "acceptable threshold (origin calibration never converged within "
                              "10 retries). This email is sent once a day regardless of whether "
                              "there were any failures, as a check that this box's email "
                              "pipeline is still working."
                              % (dailyOriginCalibFailed, dailyOriginCalibTotal),
                              userConfig, 'Daily origin-calibration digest')
                except:
                    writeLog("Error:\nUnable to send daily origin-calibration digest email")
                dailyOriginCalibTotal = 0
                dailyOriginCalibFailed = 0

            # get data sent by ucontroller
            try:
                # chunk = ser.read(ser.inWaiting())

                # improvements to tackle multiple Handling errors:
                n = ser.inWaiting()
                if n == 0:
                    # No data available yet -- normally benign (Teensy is
                    # just idle between messages). But if NOTHING has
                    # arrived for far longer than the guaranteed hourly
                    # heartbeat, the connection is almost certainly a silent
                    # zombie (old fd still "open" but pointing at a USB
                    # device that already re-enumerated under a new node,
                    # e.g. after a power brownout) -- force a reconnect.
                    if (time.time() - lastDataTime) > SERIAL_STALE_TIMEOUT:
                        print("   ... * No data from Teensy in over %d seconds -- forcing reconnect" % SERIAL_STALE_TIMEOUT)
                        try:
                            ser, attempts, timeTaken = reconnectSerial(ser)
                            print("   ... time taken: %f seconds" % timeTaken)
                            msg = ("No data received for over %d seconds; forced reconnect succeeded "
                                   "after %d attempt(s), %.1fs" % (SERIAL_STALE_TIMEOUT, attempts, timeTaken))
                            writeLog("Error:\n%s" % msg)
                            try:
                                sendEmail(msg, userConfig, 'Teensy serial auto-reconnected (stale connection)')
                            except:
                                writeLog("Error:\nUnable to send stale-reconnect email")
                            resyncTeensyAfterReconnect(ser, userConfig)
                            lastDataTime = time.time()
                        except IOError:
                            msg = "No data received for over %d seconds; forced reconnect FAILED" % SERIAL_STALE_TIMEOUT
                            writeLog("Error:\n%s" % msg)
                            try:
                                sendEmail(msg, userConfig, 'Teensy serial reconnect FAILED (stale connection)')
                            except:
                                writeLog("Error:\nUnable to send stale-reconnect-failed email")
                            raise
                    # Sleep in the kernel until the Teensy sends a byte (wakes
                    # immediately on arrival, so no latency or lost data -- bytes
                    # wait in the kernel serial buffer). The 50 ms cap only bounds
                    # how often the timed checks above run while idle. Replaces a
                    # 0.5 ms sleep that woke ~2000x/s and kept the CPU hot.
                    select.select([ser.fileno()], [], [], 0.05)
                    continue
                chunk = ser.read(n)
                lastDataTime = time.time()
                osErrorSince = None

            except OSError as e:
                now = time.time()
                if ser.is_open and (osErrorSince is None or now - osErrorSince < SERIAL_DEAD_AFTER):
                    # benign empty-read or transient kernel condition -- unless
                    # it keeps happening (see SERIAL_DEAD_AFTER)
                    if osErrorSince is None:
                        osErrorSince = now
                    time.sleep(0.01)
                    continue

                else:
                    # Either the port reports closed (USB cable jerked without
                    # the Teensy losing power), or it still reports open but
                    # every read has failed for SERIAL_DEAD_AFTER s (the Teensy
                    # crashed/restarted or lost power and re-enumerated as a
                    # new device). Reconnect to wherever it is now.
                    deadPort = ser.is_open
                    osErrorSince = None
                    print("   ... * Handling:\n%s" % e)
                    try:
                        ser, attempts, timeTaken = reconnectSerial(
                            ser, SERIAL_DEAD_RECONNECT_WAIT if deadPort else USB_BREAK_WAIT_TIME)
                        print("   ... time taken: %f seconds" % timeTaken)
                        # Logged, not emailed: the recovery is automatic (only a
                        # FAILED reconnect, below, sends an email).
                        writeLog("Catch OSError (%s):\n%s\nattempts: %s\ntime: %f" % (
                            "port dead for %ds, reconnected" % SERIAL_DEAD_AFTER if deadPort else "port closed, reconnected",
                            e, attempts, timeTaken))
                        resyncTeensyAfterReconnect(ser, userConfig)
                        lastDataTime = time.time()
                        # don't fall through: 'chunk' still holds the previous
                        # read, which would be appended to rawData a second time
                        continue

                    except IOError:
                        print("   ... * Failed to connect")
                        writeLog("Error:\nfailed to catch OSError")
                        try:
                            sendEmail("Serial connection dropped (OSError: %s) and reconnect FAILED -- "
                                      "the recording process is about to exit." % e,
                                      userConfig, 'Teensy serial reconnect FAILED (USB error)')
                        except:
                            writeLog("Error:\nUnable to send OSError-reconnect-failed email")
                        raise

            try:
                rawData += chunk.decode("utf-8")

            except Exception as e:
                # handle very rare undecodable bytes, unknown cause
                writeLog("Decoding error:\n%s\nchunk:\n%s" % (e, chunk))
                continue

            # rawData remains a list sometimes, unknown reason
            if type(rawData) == type([]):
                rawData = "".join(rawData)

            # wait for rawData to end with newline to ensure complete chunks of data are read
            if (not rawData.endswith("\n")) or rawData.strip() == "":
                continue

            # split each line of data
            rawData = [line.strip() for line in rawData.split("\n") if line.strip() != ""]
            rawData += transmitQueue
            transmitQueue = []

            for line in rawData:
                # get each transmit queue and split it into lines parsable by the following elif blocks
                if SINGLE_LINE_QUEUE and line.startswith("Q,"):
                    if not line.endswith("P,"):
                        writeLog("Error: transmit queue does not end with delimiter")

                    queue = line[(line.index("Q") + 2) : (line.index("S") - 1)].split(",")
                    slices = [int(slyce) for slyce in line[(line.index("S") + 2) : (line.index("L") - 1)].split(",")]
                    delimiters = line[(line.index("L") + 2) : (line.index("P") - 1)].split(",")
                    lastSlyce = 0

                    for ix, slyce in enumerate(slices):
                        dataLine = ",".join([delimiters[ix], *queue[lastSlyce : slyce]])
                        transmitQueue.append(dataLine)
                        lastSlyce = slyce

                # create new analog file when new file signal received from teensy:
                elif line.startswith("filename") and line.endswith(".an") and not anDir is None:
                    if analogFile:
                        analogFile.flush()
                        analogFile.close()

                    # Teensy doesn't know the subject name, so it isn't part of the
                    # name it sends over serial -- prepend it here instead, same as
                    # every other subject-prefixed file (.dat, .elog, .dirty, video).
                    analogFile = "%s_%s" % (subjectName, line.split()[-1])
                    analogFile = open(anDir + analogFile, "a")

                # analog data is always appended to deque for the 'before buffer', start saving to file once cleared
                elif line.startswith("A,") and anDir:
                    if not bufferCleared:
                        analogBuffer.append(line)

                    else:
                        analogFile.write(line + "\n")

                # deque is cleared and saved when threshold crossed signal is received
                elif line.startswith("V,") and anDir:
                    analogFile.write("\n".join(analogBuffer) + "\n")
                    analogBuffer.clear()
                    analogFile.write(line + "\n")
                    datFile.write(line + "\n")
                    bufferCleared = True

                # signal to stop saving analog data
                elif line.startswith("W,") and anDir:
                    analogFile.write(line + "\n")
                    datFile.write(line + "\n")
                    bufferCleared = False

                # .log file message: info
                elif line.startswith("I,"):
                    writeLog("Info:\n%s" % line)

                # .log file message: error
                elif line.startswith("E,"):
                    writeLog("Error:\n%s" % line)
                    emailSubject = 'Error logged in logFile'
                    emailText = ''.join([str(getTimeFormat()), str(line)])

                    try:
                        sendEmail(emailText, userConfig, emailSubject)

                    except:
                        writeLog("Error:\nUnable to send error email")

                # water consumption info, saved to .log file
                # elif line.startswith("D,"):
                elif line.startswith("K,123456"):
                    dailyWater = int(line.split(",")[1])
                    checkDailyWater(dailyWater, userConfig)
                    writeLog("Daily water: %s" % line)

                # .dat file messages
                elif line.startswith("K,"):
                    datFile.write(line + "\n")
                    # Tally origin-calibration outcomes for the daily digest
                    # (K,<SM>,105,... = failed all retries, K,<SM>,107,... =
                    # succeeded). See README.md Tag 009 / CHANGELOG.md
                    # (2026-09-15).
                    try:
                        reportType = line.split(",")[2]
                        if reportType == "105":
                            dailyOriginCalibTotal += 1
                            dailyOriginCalibFailed += 1
                        elif reportType == "107":
                            dailyOriginCalibTotal += 1
                    except IndexError:
                        pass

                # signal to send a saved param to ucontroller
                elif line.startswith("Y,"):
                    paramsFile.seek(0)  # bug in io builtin requiring this only in "a+" mode
                    paramsLines = [line for line in paramsFile]
                    paramsDict = {line.split(":")[0]: line.split(":")[1].strip() for line in paramsLines}
                    idee = line.split(",")[1]
                    # whitespace before number cus Teensy randomly misses first (few?) char(s), unknown reason
                    ser.write(((" " * 10) + paramsDict[idee].strip()).encode())
                    ser.flush()

                # analog pin nums, ignored
                elif line.startswith("P,"):
                    pass

                # signal to save persistent param to disk
                # elif line.startswith("X,"):
                #     if not paramsReset:
                #         # paramsFile.seek(2)
                #         paramsFile.truncate(0)
                #         paramsReset = True

                #     paramsFile.write("".join([line.split(",")[1], ":", line.split(",")[2]]) + "\n")

                elif line.startswith("X,"):
                    anglePressFile = open(anglePressConfigFile, "a")
                    anglePressFile.write(line.rstrip() + "\n")
                    anglePressFile.flush()
                    anglePressFile.close()

                elif line.startswith("RequestDataFromPi"):
                        sendConfigToTeensy(ser, anglePressConfigFile)
                        writeLog("...angle.config read request received from Teensy")

                elif line.startswith("ClearAnglePressConfig"):
                        with open(anglePressConfigFile, 'w'):
                            pass
                        writeLog("...angle.config file cleared")

                # save unparsed data for debugging
                else:
                    dirtyFile.write("%s - %s\n" % (time.time(), line))

                datFile.flush()
                dirtyFile.flush()

                if analogFile:
                    analogFile.flush()

                if paramsFile:
                    paramsFile.flush()

                rawData = ""

        except Exception as e:
            writeLog("stopped parsing data\n%s" % e)
            writeLog("lines unparsed:\n%s" % rawData if len(rawData) > 0 else "no unparsed lines")

            if analogFile:
                analogFile.close()

            if paramsFile:
                paramsFile.close()

            datFile.close()
            dirtyFile.close()
            return


def debugMonitor(ser):
    data = ""
    ticks0 = 0
    lastTimestamp = 0
    currentTimestamp = -1

    while True:
        try:
            chunk = ser.readline(ser.inWaiting())

        except OSError as e:
            print("   ... * %s: Handling:\n%s" % (datetime.datetime.now(), e))
            startTime = time.time()
            connected = False
            attempts = 0

            while (time.time() - startTime < 5) and not connected:
                try:
                    attempts += 1
                    ser = getSerialConnection(BAUDRATE, os.path.join("/dev/serial/by-id", os.listdir("/dev/serial/by-id")[0]))
                    connected = True
                    currentTimestamp = -1

                except:
                    continue

            else:
                if connected:
                    print("   ... took %s attempt(s) to reconnect" % attempts)
                    print("   ... time taken: %f seconds" % (time.time() - startTime))

                else:
                    print("   ... * Failed to connect after")
                    raise IOError

        try:
            data += chunk.decode("utf-8")

        except Exception as e:
            print(e)
            print("\nchunk:\n%s\n" % chunk)
            continue

        if (not data.endswith("\n")) or data == "":
            continue

        data = [line.strip() for line in data.split("\n") if line.strip() != ""]

        for line in data:
            if (not (line.startswith("A,") or line.startswith("V,") or line.startswith("W,"))) and ("A," in line or "V," in line or "W," in line):
                print("\ninterrupted:\n%s\n" % line)
                continue

            if line.startswith("A,"):
                if -1 == currentTimestamp and 0 != lastTimestamp:
                    currentTimestamp = int(line.split(",")[1])
                    print("last: %s | current: %s" % (lastTimestamp, currentTimestamp))

                else:
                    lastTimestamp = int(line.split(",")[1])

                ticks0 += 1

                if ticks0 == 100000:
                    print(line)
                    ticks0 = 0

                continue

            print(line)

        data = ""


def sigIntHandler(sig, frame):
    writeLog("program ended by user")
    raise Exception


def getNtpRequest(server, tries=4):
    def tryMultipleRequests(client, server, tries):
        if tries == 0:
            raise Exception

        try:
            return client.request(server, timeout=5)

        except:
            # Must return here -- without it, a retry that succeeds after
            # an earlier failed attempt has its result silently discarded
            # (this frame would fall through and implicitly return None),
            # so the caller sees a spurious failure even though NTP
            # actually answered. Was previously "tryMultipleRequests(...)"
            # with no return.
            return tryMultipleRequests(client, server, tries - 1)

    client = ntplib.NTPClient()
    return tryMultipleRequests(client, server, tries)


def addCrontab(userConfig):
    minute = userConfig["Daily_Time"].split(":")[1]
    hour = userConfig["Daily_Time"].split(":")[0]
    cmd = "script=\"convertAndTransfer.py\" ; cwd=\"$PWD/\" ; echo \"%s %s * * * cd $cwd ; sudo python3 $cwd/$script\" | crontab -" % (minute, hour)

    try:
        print(cmd)
        subprocess.run(cmd, shell=True)

    except Exception as e:
        writeLog("failed to add convertAndTransfer crontab:\n%s" % e)


def removeCrontab():
    cmd = "crontab -r"

    try:
        subprocess.run(cmd, shell=True)

    except Exception as e:
        writeLog("failed to remove convertAndTransfer crontab:\n%s" % e)

def main():
    """
    Main function to compile/upload Teensy code and log the Teensy outputs.
    """

    # Include state machine header files
    includeSMHeader('SetStateMachineTP.h', 'StateMachineHeaders.h')

    # Read user configuration
    userConfig = getUserConfig('userInfo.in', '=')
    # RPi_Pass/WD_Pass/WD_Email were pulled out of userInfo.in into their own
    # gitignored file (same shared value fleet-wide, kept out of version
    # control) -- merged back into userConfig here so every existing
    # userConfig['RPi_Pass']/['WD_Pass']/['WD_Email'] read below still works
    # unchanged. See README.md Tag 012 / CHANGELOG.md.
    userConfig.update(getUserConfig('wdCred.in', '='))

    # Sync RPi system time
    # if RPI:
    #    syncRPiTime(userConfig)

    # Experiment start timeT
    expStartTime = time.time()
  
    # Backup code before uploading
    backupCodeFolder(userConfig["Subject_Name"])

    # Compile and upload Teensy code
    compileUploadTeensy(userConfig)

    # Open Teensy main serial port
    time.sleep(1)
    ser = getSerialConnection(BAUDRATE, os.path.join("/dev/serial/by-id", os.listdir("/dev/serial/by-id")[0]))

    analogDir = None
    analogBuffer = 0
    analogEnabled = userConfig["Analog"].lower() == "true"

    if analogEnabled:
        analogDir = ''.join(['Analog-', userConfig['Subject_Name'], '/'])
        analogBuffer = int(userConfig["Before_Buffer"])

        if not os.path.exists(analogDir):
            os.makedirs(analogDir)

    # Setup GPIO
    if RPI:
        setupGPIO(userConfig)

    # Sync Teensy time with NTPServer
    syncTimeNTP(ser, userConfig)

    logFile = "".join([userConfig["Subject_Name"], "-", getTimeFormat(), ".elog"])
    logFile = open(logFile, "w")
    logFile.write("%s\n%s\n" % (getTimeFormat(), "-" * 20))
    writeLog.file = logFile

    # Add automated file transfer crontab
    if ADD_CRON:
        addCrontab(userConfig)

    # Install health-check crons; alert if this Pi reboots while running
    boxHealth.start('maincode')

    # Start parsing data
    if not exitInst.exitStatus:
        signal.signal(signal.SIGINT, sigIntHandler)

        if not DEBUG_MONITOR:
            parseData(ser, userConfig, analogDir, analogBuffer)
        else:
            debugMonitor(ser)

    # Remove automated file transfer crontab
    if ADD_CRON:
        removeCrontab()

    # Close serial and clean GPIO
    ser.close()

    # close log file
    logFile.close()

    if RPI:
        GPIO.cleanup()


if __name__ == "__main__":
    global exitInst
    exitInst = safeExit()
    main()
    writeLog('   ... Program ended successfully.')
