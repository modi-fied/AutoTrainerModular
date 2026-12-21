#!/usr/bin/python3

"""
PiCamMain_picamera2.py -- picamera2/libcamera/gpiod based replacement for
PiCamMain.py, for boxes running Raspberry Pi OS Bookworm/Trixie (Pi4 or Pi5),
where the legacy `picamera`/RPi.GPIO stack is no longer available.

Built and verified against a Pi4 (Bookworm, libgpiod 1.6.3, picamera2 0.3.22,
Camera Module 3 Wide NoIR / imx708_wide_noir attached). NOT YET TESTED on a
Pi5 (Trixie ships libgpiod 2.2.1 -- a different GPIO API, see GPIO SECTION
below) -- that is the one part of this file expected to need a second
backend before it will run unmodified on a Pi5 box.

-----------------------------------------------------------------------------
CAMERA-TYPE COMPATIBILITY -- what to change for a different camera module
-----------------------------------------------------------------------------
This file is written to be camera-agnostic where possible: it asks libcamera
for a video configuration matching the requested resolution/frame rate
(PiCameraObject.configureSensor()) rather than hard-coding a per-sensor mode
table the way the old picamera-based code did (that old table only knew
about OV5647/IMX219 and doesn't apply to any current sensor anyway). At
startup it also logs the detected sensor and warns (validateFrameRate()) if
the requested Camera_FPS isn't actually achievable at Camera_Resolution on
whatever sensor is physically attached -- so a camera swap that silently
can't hit the configured frame rate shows up in the log immediately instead
of as a mystery "sped up video" support request later.

What still needs a human to check/adjust per camera module:

* Camera Module 3 (imx708) / Module 3 Wide / Module 3 NoIR variants
    - Has autofocus, but this code always runs it in fixed MANUAL focus
      (AfMode=0), set from Lens_Position in camInfoX.in (diopters, i.e.
      1/metres -- 1.0 = 1m). Leave Lens_Position out of a camInfoX.in
      entirely to skip setting it and keep whatever the camera's own
      default/last focus state is. AF/LensPosition controls are only sent
      when the sensor reports AF support at all (see
      PiCameraObject.configureSensor's camera_controls check), so this is
      safe to leave as-is on non-AF sensors. If you want continuous AF
      instead of fixed manual focus, that's the place to change it
      (AfMode=2), though for a fixed behaviour box a stable manual focus is
      usually preferable to AF hunting during a trial.
    - NoIR variants have no IR-cut filter -- expect a pink/magenta cast
      under visible light and correct-looking color only under IR lighting
      (as intended for IR-lit behaviour boxes).
    - Max resolution 4608x2592. At the box's usual low output resolution
      (e.g. 640x360) the sensor's binned/cropped modes apply -- verify
      achievable fps at your chosen Camera_Resolution via the startup log
      (validateFrameRate() prints the actual sensor_modes table).

* HQ Camera (imx477)
    - No autofocus -- has a manual/removable lens instead. Back-focus and
      aperture are physically set on the lens, not in software; nothing to
      change here for that.
    - Larger sensor, higher max resolution (4056x3040) but noticeably lower
      max fps at full resolution than Camera Module 3. Check the
      validateFrameRate() warning at startup before assuming a high
      Camera_FPS is achievable -- it very likely is fine at the box's usual
      cropped/low resolution, but confirm rather than assume.
    - Needs a manually attached CS/C-mount lens; there is no NoIR-equivalent
      variant distinction to worry about in software.

* Global Shutter Camera (imx296)
    - No autofocus, manual lens (same as HQ Camera).
    - Global shutter instead of rolling shutter -- this is the module to
      prefer if fast-moving parts (e.g. a joystick/lever) show skew/wobble
      artifacts with a rolling-shutter sensor. Lower native resolution
      (1456x1088) than Module 3 or HQ Camera; check validateFrameRate()'s
      output for the actual achievable fps at your configured resolution.
    - Monochrome and color versions exist -- format handling here doesn't
      assume either way (picamera2/libcamera negotiate this automatically),
      but if you use the mono version, Camera_Resolution/lighting choices
      that assume color WB (ColourGains) are not meaningful -- gain-file
      ColourGains values are simply ignored by a mono sensor.

In all cases: Camera_Resolution, Camera_FPS, Camera_Rotation, Camera_Pin and
the rest of camInfoM.in's settings are unchanged and mean the same thing as
before -- swapping camera hardware is a config change (and a look at the
startup log to confirm the requested fps is achievable), not a code change,
except for the AF-specific behaviour noted above.
-----------------------------------------------------------------------------
GPIO SECTION -- v1 vs v2 gpiod API (Pi4 Bookworm vs Pi5 Trixie)
-----------------------------------------------------------------------------
Pi4 (Bookworm) ships libgpiod 1.6.3 -- the "v1" Python API used below
(gpiod.Chip/get_line/request/event_wait/event_read). Pi5 (Trixie) ships
libgpiod 2.2.1 -- a different "v2" API (gpiod.request_lines/LineSettings,
as used in Bapun's Pi5 port). These are not source-compatible with each
other. GPIOEdgeWatcher below is deliberately the only place in this file
that talks to gpiod directly, so that a v2 backend can be added there later
(selected by checking whether gpiod.api_version exists) without touching
anything else -- recording logic, timestamp handling, etc. do not know or
care which gpiod API is underneath.

Both boards were confirmed (by directly checking) to expose /dev/gpiochip4
as a symlink to the correct real chip (BCM2711 pinctrl on Pi4, RP1 pinctrl
on Pi5) -- so the chip PATH does not need to differ between boards, only
the API used to talk to it.
-----------------------------------------------------------------------------
"""

import os
import io
import sys
import time
import glob
import signal
import logging
import argparse
import datetime
import threading
import queue as queue
import smtplib
import email.mime.text
import base64
import csv
import re
import subprocess  # used only for the Slave-Pi convertAndTransfer.py cron install below
import boxHealth   # health-check crons: auto-restart this camera if it dies -- see boxHealth.py
import gpioRawLog  # every trigger edge before debouncing (noise diagnosis) -- see gpioRawLog.py
import socketserver as socketserver
from http import server as server

import numpy
import netifaces
import gpiod

from picamera2 import Picamera2
from picamera2.encoders import H264Encoder, MJPEGEncoder
from picamera2.outputs import FileOutput, CircularOutput
from libcamera import Transform


# =============================================================================
# Config / time helpers (unchanged from PiCamMain.py -- same file formats,
# same strict "no inline comments" parser expected by camInfoM.in/userInfo.in)
# =============================================================================

def getTimeFormat(withTime=False, dash=False):
    """Get the current time format in YYYY-MM-DD HH-MM-SS."""

    now = datetime.datetime.now()
    if withTime:
        if dash:
            timeFormat = now.strftime('%Y-%m-%d-%H-%M-%S')
        else:
            timeFormat = now.strftime('%Y%m%d%H%M%S')
    else:
        if dash:
            timeFormat = now.strftime('%Y-%m-%d')
        else:
            timeFormat = now.strftime('%Y%m%d')

    return timeFormat


def getUserConfig(fileName, splitterChar):
    """Read a settings file (e.g. camInfoM.in) as a dictionary.

    Same strict format as PiCamMain.py's parser: one setting per line, no
    inline comments (put comments on their own line) -- this parser does
    not strip trailing comments, only splits on the first '=' character.
    """

    userConfig = {}
    with open(fileName) as configFile:
        for eachLine in configFile:
            if '=' in eachLine:
                (settingName, settingValue) = eachLine.split(splitterChar)
                settingName = settingName.strip()
                settingValue = settingValue.strip()
                userConfig[settingName] = settingValue
    return userConfig


def removeFDir(path, backup=False, empty=False):
    """Remove files/directories with additional option
       empty: True (remove only when dir is empty)
    """

    if os.path.exists(path):
        if os.path.isfile(path):
            os.remove(path)
        if os.path.isdir(path):
            if empty:
                if not os.listdir(path):
                    os.rmdir(path)
            else:
                os.rmdir(path)


def syncTimeFromMaster(userConfig):
    """Sync this (Slave) Pi's system clock directly from the Master Pi's
    current clock over SSH, instead of querying an external NTP server.

    Master's own clock, and the Teensy's clock (synced FROM Master via
    MainCode.py's syncTimeNTP()), are the two other clocks this Pi's
    .events/.frames timestamps need to line up with. Having this Pi query
    the same external NTP server independently still means each of the
    three devices syncs at a slightly different moment, over a slightly
    different network path -- querying Master directly instead pins this
    Pi to the exact same reference Master (and by extension the Teensy)
    already used, minimizing initial drift between all three at the start
    of a session. Uses the same RPi_ID/RPi_Pass credentials (and sshpass)
    FileTransfer.py already relies on for its own SSH-based rsync calls;
    userConfig['RPi_IP'] is Master's IP (this camera's own IP is
    cameraConfig['RPi_IP'], a separate value -- see camInfoS.in vs
    userInfo.in). Must run BEFORE PiCameraObject() is constructed, since
    WallClockAnchor captures its monotonic-to-wall-clock reference point at
    construction time.
    """

    masterIP = userConfig['RPi_IP']
    sshUser = userConfig['RPi_ID']

    try:
        sshPass = base64.b64decode(base64.b64decode(userConfig['RPi_Pass'])).decode()
        cmd = ("sshpass -p '%s' ssh -o ConnectTimeout=5 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null "
               "%s@%s date +%%s.%%N" % (sshPass, sshUser, masterIP))
        result = subprocess.run(cmd, shell=True, capture_output=True, text=True, timeout=10)
        masterEpoch = float(result.stdout.strip())

        os.system('echo 3 | sudo date ' + time.strftime('%m%d%H%M%Y.%S', time.localtime(masterEpoch)) + '>/dev/null 2>&1')
        logging.debug('Slave RPi time synced directly from Master (' + masterIP + '): ' +
                       getTimeFormat(withTime=True, dash=True))
    except Exception as e:
        logging.warning('Slave RPi time sync from Master (%s) failed: %s -- continuing with existing clock' %
                         (masterIP, e))


def addConvertTransferCron(userConfig):
    """
    Install a daily cron job to run convertAndTransfer.py on THIS Pi, at the
    time specified by Daily_Time in userInfo.in.

    MainCode.py's own addCrontab() only ever runs on the Master Pi (MainCode.py
    is never deployed to the Slave camera Pi), so a Slave box otherwise never
    gets convertAndTransfer.py scheduled at all -- even though the script
    itself already auto-detects Master vs Slave by IP (see
    findOwnCameraConfig() in convertAndTransfer.py) and runs correctly on
    either. Only called for Camera_Type == Slave (see __main__ below); the
    Master's own cron entry, managed by MainCode.py, is left untouched.
    """

    minute = userConfig["Daily_Time"].split(":")[1]
    hour = userConfig["Daily_Time"].split(":")[0]
    cmd = ("script=\"convertAndTransfer.py\" ; cwd=\"$PWD/\" ; "
           "echo \"%s %s * * * cd $cwd ; sudo python3 $cwd/$script\" | crontab -") % (minute, hour)

    try:
        subprocess.run(cmd, shell=True)
        logging.debug("Installed daily convertAndTransfer.py cron job (Slave Pi) at %s:%s" % (hour, minute))
    except Exception as e:
        logging.debug("Failed to add convertAndTransfer.py crontab (Slave Pi): %s" % e)


def removeConvertTransferCron():
    """
    Remove the convertAndTransfer.py cron job installed by
    addConvertTransferCron() above, mirroring MainCode.py's removeCrontab().
    Only called for Camera_Type == Slave (see exitSafely() below).
    """

    try:
        subprocess.run("crontab -r", shell=True)
        logging.debug("Removed convertAndTransfer.py cron job (Slave Pi)")
    except Exception as e:
        logging.debug("Failed to remove convertAndTransfer.py crontab (Slave Pi): %s" % e)


class safeExit:
    """Class to exit the program safely."""

    exitStatus = False

    def __init__(self):
        signal.signal(signal.SIGINT, self.exitNow)
        signal.signal(signal.SIGTERM, self.exitNow)

    def exitNow(self, signum, frame):
        self.exitStatus = True


def getIP():
    """Return RPi IP address."""

    return netifaces.ifaddresses('eth0')[netifaces.AF_INET][0]['addr']


# =============================================================================
# WallClockAnchor -- converts monotonic-clock timestamps (from gpiod edge
# events and from the camera/sensor) into wall-clock epoch time, so that
# .events, .frames, and the Teensy's .dat file are all comparable on the same
# clock basis without sampling wall-clock directly at high frequency (which
# is what caused the GPIO capture-lag bug on the legacy code, and what
# regressed continuous-mode .frames precision in the Pi5 port).
#
# The kernel timestamps gpiod edge events with CLOCK_MONOTONIC. picamera2's
# per-frame SensorTimestamp metadata is also a monotonic/boottime-style
# clock, not wall-clock. Both are converted through this same anchor so
# .events and .frames end up on one consistent clock family.
#
# NOTE: the exact clock source backing gpiod's event timestamp and
# picamera2's SensorTimestamp should be sanity-checked on real hardware
# (e.g. log both a gpiod event timestamp and a SensorTimestamp alongside
# time.monotonic() over a known interval and confirm they advance at the
# same rate) before fully trusting sub-frame precision from this anchor --
# I could not execute picamera2/gpiod code myself to verify this directly.
# =============================================================================

class WallClockAnchor:
    """Maps CLOCK_MONOTONIC-based timestamps to wall-clock epoch time.

    NOTE: "wall-clock" here deliberately means the same local-time-shifted
    pseudo-epoch used everywhere else in this codebase (time.time() -
    time.timezone), NOT true UTC epoch time. The Teensy's own clock is
    synced the same way (see syncTimeNTP() in MainCode.py: 'timeT = T +
    str(response.tx_time + TimeDiffUTC)'), and the legacy PiCamMain.py's
    getTime() applies the identical shift. If this class returned plain
    time.time() instead, filenames (v90-<seconds-since-midnight>) and every
    timestamp in .events/.frames would be in UTC while .dat stays on local
    time -- exactly the kind of clock-domain mismatch this whole rewrite
    exists to eliminate. India (IST) has no DST, so a fixed offset is
    correct here same as it was in the original code; if this file is ever
    used somewhere with DST, this would need revisiting the same way the
    original's commented-out dstStatus() logic would.
    """

    def __init__(self, refresh_interval=300):
        self._lock = threading.Lock()
        self._refresh_interval = refresh_interval
        self._last_refresh = 0
        self._wall_at_anchor = None
        self._mono_at_anchor = None
        self.refresh(force=True)

    def refresh(self, force=False):
        now_mono = time.monotonic()
        if not force and (now_mono - self._last_refresh) < self._refresh_interval:
            return
        with self._lock:
            self._wall_at_anchor = time.time() - time.timezone
            self._mono_at_anchor = now_mono
            self._last_refresh = now_mono

    def monotonic_to_wall(self, mono_seconds):
        """Convert a CLOCK_MONOTONIC timestamp (seconds, float) to wall-clock epoch seconds."""

        self.refresh()
        with self._lock:
            return self._wall_at_anchor + (mono_seconds - self._mono_at_anchor)

    def now_wall(self):
        """Current wall-clock epoch time via the same anchor (for consistency)."""

        return self.monotonic_to_wall(time.monotonic())


# =============================================================================
# GPIO edge detection (gpiod v1 API -- see GPIO SECTION in the module
# docstring above). This is the one class that would need a v2 backend for
# Pi5/Trixie; nothing else in this file talks to gpiod directly.
# =============================================================================

class GPIOEdgeWatcher:
    """Watches one GPIO line for edge events using libgpiod's v1 Python API.

    Timestamps come from the kernel's own edge-event timestamp (LineEvent.sec
    / .nsec, CLOCK_MONOTONIC), captured at the true moment of the edge -- NOT
    sampled later when the debounce check or the consuming code gets around
    to it. Debouncing only decides whether to trust/keep an edge; it must
    never be the source of the recorded time (this was the bug fixed in
    PiCamMain.py's interruptGPIO/_verifyGPIOStable).

    Each queued event is (pinStatus, wallTime, wallTime, frameTime):
    - wallTime (indices 1 and 2) is the GPIO edge's own wall-clock time --
      what recordCircular()/recordContinuous() use for T1/T2 timeouts,
      buffer-window math, and filenames. Kept in both slots for backward
      compatibility with that control-flow code.
    - frameTime (index 3) is FrameTimestampTracker's latest captured frame
      wall-time as of the edge, i.e. the same clock reading that ends up
      logged (relative to t0) in the .frames file, mirroring legacy
      PiCamMain.py's camTime column. This is what .events should print in
      its last column so events can be matched to a specific line in
      .frames, rather than the raw (unquantized) edge time.
    """

    def __init__(self, chip_path, pin, anchor, frameTimestamps, debounce_time=0.05, consumer="picam-gpio",
                 rawLog=None):
        self.anchor = anchor
        self.rawLog = rawLog   # gpioRawLog.RawEdgeLog: every edge, before debouncing
        self.frameTimestamps = frameTimestamps
        self.debounce_time = debounce_time
        self.eventQueue = queue.Queue()

        self._chip = gpiod.Chip(chip_path)
        self._line = self._chip.get_line(pin)
        self._line.request(
            consumer=consumer,
            type=gpiod.LINE_REQ_EV_BOTH_EDGES,
            flags=gpiod.LINE_REQ_FLAG_BIAS_PULL_DOWN,
        )

        self._lastStatus = None
        self._stopRequested = False
        self._thread = threading.Thread(name="GPIOEdgeWatcher", target=self._run, daemon=True)
        self._thread.start()

    def _run(self):
        while not self._stopRequested:
            try:
                if self._line.event_wait(sec=0, nsec=100_000_000):  # 100ms poll
                    event = self._line.event_read()
                    edge_mono = event.sec + event.nsec / 1e9
                    pinStatus = 1 if event.type == gpiod.LineEvent.RISING_EDGE else 0

                    # capture the real edge time immediately, before any debounce check
                    wallTime = self.anchor.monotonic_to_wall(edge_mono)
                    if self.rawLog is not None:
                        self.rawLog.write(wallTime, pinStatus)
                    # snapshot the latest tracked frame time at the same instant,
                    # so it doesn't drift forward while the debounce check sleeps
                    frameTime = self.frameTimestamps.latest()
                    if frameTime is None:
                        frameTime = wallTime

                    if pinStatus != self._lastStatus:
                        self._lastStatus = pinStatus
                        threading.Thread(
                            target=self._verifyStable,
                            args=(pinStatus, wallTime, frameTime),
                            daemon=True,
                        ).start()
            except Exception as e:
                logging.debug("GPIOEdgeWatcher: error reading event: %s" % e)
                time.sleep(0.05)

    def _verifyStable(self, pinStatus, wallTime, frameTime):
        time.sleep(self.debounce_time)
        try:
            currentVal = self._line.get_value()
        except Exception as e:
            logging.debug("GPIOEdgeWatcher: error reading line value: %s" % e)
            return
        if currentVal == pinStatus:
            # edge confirmed stable -- enqueue using the ORIGINAL edge/frame
            # timestamps captured in _run(), not new samples taken now
            self.eventQueue.put((pinStatus, wallTime, wallTime, frameTime))

    def stop(self):
        self._stopRequested = True
        try:
            self._line.release()
        except Exception:
            pass
        try:
            self._chip.close()
        except Exception:
            pass


# =============================================================================
# Email (mirrors MainCode.py's sendEmail -- same userInfo.in credentials,
# same once-per-cooldown throttling philosophy established for the
# time-sync-failure email, so storage alerts don't flood the inbox either)
# =============================================================================

def sendEmail(errorMessage, userConfig, emailSubject=None):
    """Send an alert email using the same SMTP credentials as MainCode.py."""

    if userConfig.get('Enable_Email', 'False').lower() != 'true':
        return

    try:
        recipientName = userConfig['Name']
        recipientEmail = userConfig['Email']
        emailUser = userConfig['WD_Email']
        # WD_Pass may be absent or blank (a local relay that needs no auth --
        # see userInfo.in's WD_SMTP). In that case leave emailPass empty and
        # skip the login below rather than returning without sending.
        rawCred = userConfig.get('WD_Pass', '')
        tmpCred = rawCred.split('|||')
        emailPass = ''

        if len(tmpCred) == 2:
            encoded_password = tmpCred[1].encode()
            for i in range(int(tmpCred[0])):
                encoded_password = base64.b64decode(encoded_password)
            emailPass = encoded_password.decode()
        elif rawCred.strip():
            logging.debug("sendEmail: invalid WD_Pass format")
            return

        ipAddress = getIP()
        subject = (emailSubject or 'Issue with camera') + ' in box: ' + userConfig.get('Box_Name', '')
        body = ''.join(['Hello ', recipientName, ',\n\n',
                        errorMessage, '\n\n',
                        'Date and Time: ', getTimeFormat(), '\n\n',
                        'The IP address: ', ipAddress, '\n\n',
                        '-RPi Camera Watchdog'])

        msg = email.mime.text.MIMEText(body)
        msg['Subject'] = subject
        msg['From'] = emailUser
        msg['To'] = recipientEmail

        smtpAddress = userConfig['WD_SMTP'].lower()
        smtpPort = int(userConfig['WD_SMTP_Port'])
        if userConfig['WD_SSL'].lower() == 'true':
            # timeout: a relay that accepts but never replies must not hang this thread
            s = smtplib.SMTP_SSL(smtpAddress, smtpPort, timeout=20)
        else:
            # timeout: a relay that accepts but never replies must not hang this thread
            s = smtplib.SMTP(smtpAddress, smtpPort, timeout=20)

        s.ehlo()
        if emailPass:
            s.login(emailUser, emailPass)
        s.sendmail(emailUser, recipientEmail, msg.as_string())
        s.close()
        logging.debug("sendEmail: sent to %s" % recipientName)

    except Exception as e:
        logging.debug("sendEmail: FAILED to send: %s" % e)


# =============================================================================
# Storage monitor -- background thread, throttled email (once per cooldown,
# not once per check) -- new capability, requested in place of Bapun's
# unreviewed StorageMonitor.py module dependency.
# =============================================================================

class StorageMonitor:
    def __init__(self, userConfig, checkPath, thresholdPct=85.0,
                 intervalSec=600, cooldownSec=86400):
        self.userConfig = userConfig
        self.checkPath = checkPath
        self.thresholdPct = thresholdPct
        self.intervalSec = intervalSec
        self.cooldownSec = cooldownSec
        self._lastEmailTime = 0
        self._stopRequested = False
        self._thread = threading.Thread(name="StorageMonitor", target=self._run, daemon=True)

    def start(self):
        self._thread.start()

    def stop(self):
        self._stopRequested = True

    def _usagePercent(self):
        st = os.statvfs(self.checkPath)
        total = st.f_blocks * st.f_frsize
        free = st.f_bavail * st.f_frsize
        used = total - free
        if total == 0:
            return 0.0
        return 100.0 * used / total

    def _run(self):
        while not self._stopRequested:
            try:
                pct = self._usagePercent()
                logging.debug("StorageMonitor: %s usage %.1f%%" % (self.checkPath, pct))
                if pct >= self.thresholdPct:
                    now = time.time()
                    if (now - self._lastEmailTime) >= self.cooldownSec:
                        self._lastEmailTime = now
                        sendEmail(
                            "Storage at %.1f%% on %s (threshold %.1f%%). "
                            "Free up space or check convertAndTransfer.py transfers."
                            % (pct, self.checkPath, self.thresholdPct),
                            self.userConfig,
                            emailSubject='Storage nearly full',
                        )
            except Exception as e:
                logging.debug("StorageMonitor: check failed: %s" % e)

            for _ in range(int(self.intervalSec)):
                if self._stopRequested:
                    break
                time.sleep(1)


class CameraStalenessWatchdog:
    """Detects a fully wedged camera pipeline -- not just a wedged encoder
    (see _recoverWedgedCamera()) -- by watching whether FrameTimestampTracker
    is still advancing at all.

    Confirmed real-world case (2026-08-25 17:28 to 2026-08-27 20:29, Slave
    box): the whole picamera2/libcamera/V4L2 pipeline wedged inside a kernel
    ioctl (vc_sm_cma_vchi_send_msg -- the VCHIQ shared-memory path to the
    VideoCore GPU firmware), not just the encoder. Frame capture stopped
    completely, so _extractBufferClip()'s zero-buffered-flush watchdog never
    ran at all -- it only checks at GPIO-trigger time, and whatever would
    have called into the camera object to service that trigger was itself
    blocked. No exception was ever raised anywhere (not in this log, not in
    stderr) -- the block is inside a C-extension call that never returns
    control to Python -- so nothing short of an independent thread watching
    frame timestamps can catch this category of failure.

    Deliberately does NOT attempt any in-process camera recovery (unlike
    _recoverWedgedCamera()): any call into the camera object from this
    thread risks blocking on the same wedge, which would silently disable
    the watchdog itself. A full OS reboot is the only fix confirmed to
    actually clear this wedge -- SIGTERM did nothing, and even SIGKILL only
    freed the process, not the underlying kernel/GPU firmware state. Relies
    on boxHealth.py's 5-min cron check to bring PiCamMain_picamera2.py back
    up afterward (the @reboot crontab entry this used to assume never
    existed -- found 2026-12-04, cameras stayed off for days).
    """

    def __init__(self, cam, userConfig, staleThresholdSec=60, checkIntervalSec=10,
                 rebootCooldownSec=900, markerFile='/home/pi/.camera_watchdog_last_reboot'):
        self.cam = cam
        self.userConfig = userConfig
        self.staleThresholdSec = staleThresholdSec
        self.checkIntervalSec = checkIntervalSec
        self.rebootCooldownSec = rebootCooldownSec
        self.markerFile = markerFile
        self._lastEmailTime = 0
        self._stopRequested = False
        self._thread = threading.Thread(name="CameraStalenessWatchdog", target=self._run, daemon=True)

    def start(self):
        self._thread.start()

    def stop(self):
        self._stopRequested = True

    def _lastRebootAge(self):
        try:
            with open(self.markerFile) as f:
                return time.time() - float(f.read().strip())
        except Exception:
            return None

    def _markRebootNow(self):
        try:
            with open(self.markerFile, 'w') as f:
                f.write('%f' % time.time())
        except Exception as e:
            logging.debug("CameraStalenessWatchdog: could not write marker file: %s" % e)

    def _run(self):
        while not self._stopRequested:
            for _ in range(int(self.checkIntervalSec)):
                if self._stopRequested:
                    return
                time.sleep(1)

            try:
                latest = self.cam.latestFrameWallTime()
            except Exception as e:
                logging.debug("CameraStalenessWatchdog: could not read latest frame time: %s" % e)
                continue

            if latest is None:
                continue  # camera hasn't produced a first frame yet

            age = time.time() - latest
            if age < self.staleThresholdSec:
                continue

            # Loop guard: if a watchdog reboot already happened recently,
            # this is likely a persistent fault a reboot won't fix (or the
            # new process hasn't finished re-initializing yet) -- alert
            # instead of rebooting again, so a bad box can't cycle forever
            # unattended.
            lastRebootAge = self._lastRebootAge()
            if lastRebootAge is not None and lastRebootAge < self.rebootCooldownSec:
                logging.warning(
                    "CameraStalenessWatchdog: no new frame in %.0fs, but already "
                    "rebooted %.0fs ago (< %.0fs cooldown) -- alerting only, not "
                    "rebooting again" % (age, lastRebootAge, self.rebootCooldownSec)
                )
                now = time.time()
                if (now - self._lastEmailTime) >= self.rebootCooldownSec:
                    self._lastEmailTime = now
                    sendEmail(
                        "Camera pipeline stalled (no new frame in %.0fs) and a "
                        "watchdog reboot already happened %.0fs ago -- this may be "
                        "a persistent fault needing manual attention, not rebooting "
                        "again automatically." % (age, lastRebootAge),
                        self.userConfig,
                        emailSubject='Camera watchdog: repeated stall',
                    )
                continue

            # No email here: this is routine recovery -- boxHealth.py's 5-min
            # check relaunches the camera after the reboot. A person is only
            # emailed if that fails (boxHealth 'camera-gave-up') or the stall
            # repeats within the cooldown (the email above).
            logging.warning(
                "CameraStalenessWatchdog: no new frame in %.0fs (threshold %.0fs) -- "
                "camera pipeline appears wedged, rebooting" % (age, self.staleThresholdSec)
            )
            self._markRebootNow()
            try:
                subprocess.run(['sudo', 'reboot'], timeout=30)
            except Exception as e:
                logging.warning("CameraStalenessWatchdog: reboot command failed: %s" % e)
            return


class PreSessionTimeSyncer:
    """NOT CURRENTLY USED -- see the (commented-out) instantiation in
    __main__. Superseded by MainCode.py's SYNC_SLAVE_PI_WITH_MASTER_CLOCK,
    where Master now PUSHES this same sync to the Slave shortly before each
    session (syncSlavePiClock()) instead of the Slave pulling it on its own
    schedule. Left defined here as a documented fallback, not deleted.

    Periodically re-syncs this Pi's clock from Master shortly before each
    scheduled recording window, mirroring MainCode.py's PRE_SESSION_SYNC_*
    mechanism for the Teensy.

    syncTimeFromMaster() alone (called once at process startup, see
    __main__) only pins this Pi to Master's clock at that one moment --
    hours before a given session, in practice. In between, this Pi's own
    (perfectly good, NTP-disciplined) system clock gradually corrects itself
    back away from that one-time value, while Master and the Teensy get
    freshly re-synced to each other right before every single session (see
    MainCode.py's pre-session resync). Left alone, that reopens exactly the
    gap syncTimeFromMaster() was meant to close -- confirmed directly from
    real pilot data (Slave drifting ~14s away from Master over the ~2 hours
    between process startup and the next session). Re-running the same sync
    shortly before each scheduled window keeps all three clocks tightly
    bunched at the moment that actually matters -- the start of a session --
    the same way MainCode.py already does for the Teensy.

    Also force-refreshes WallClockAnchor immediately after each sync instead
    of waiting for its own periodic refresh_interval (default 300s): a
    system clock step doesn't retroactively fix an anchor captured before
    it, and .events/.frames timestamps go through that anchor, not a direct
    clock read -- so without this, the sync could apply too late to reach
    the very session it was meant for.
    """

    def __init__(self, userConfig, cam, recordStart, leadMinutes=3, checkIntervalSec=5, toleranceSec=10):
        self.userConfig = userConfig
        self.cam = cam
        self.startSec = [h * 3600 + m * 60 for (h, m) in recordStart]
        self.leadSec = leadMinutes * 60
        self.checkIntervalSec = checkIntervalSec
        self.toleranceSec = toleranceSec
        self._lastSyncedEpoch = {}
        self._stopRequested = False
        self._thread = threading.Thread(name="PreSessionTimeSyncer", target=self._run, daemon=True)

    def start(self):
        self._thread.start()

    def stop(self):
        self._stopRequested = True

    def _run(self):
        while not self._stopRequested:
            try:
                now = datetime.datetime.now()
                nowSec = now.hour * 3600 + now.minute * 60 + now.second
                nowEpoch = time.time()

                for windowSec in self.startSec:
                    syncAtSec = (windowSec - self.leadSec) % 86400
                    # Wrap-aware distance, so a window near midnight (e.g.
                    # syncAtSec=2, nowSec=86398) still reads as "4s away",
                    # not "86396s away".
                    diff = min((nowSec - syncAtSec) % 86400, (syncAtSec - nowSec) % 86400)
                    if diff <= self.toleranceSec:
                        last = self._lastSyncedEpoch.get(windowSec, 0)
                        if nowEpoch - last > 3600:  # don't re-fire again for ~1hr (safely re-arms for tomorrow's occurrence, not this one)
                            logging.debug("PreSessionTimeSyncer: re-syncing clock from Master ahead of %02d:%02d session" %
                                          (windowSec // 3600, (windowSec % 3600) // 60))
                            syncTimeFromMaster(self.userConfig)
                            self.cam.anchor.refresh(force=True)
                            self._lastSyncedEpoch[windowSec] = nowEpoch
            except Exception as e:
                logging.debug("PreSessionTimeSyncer: check failed: %s" % e)

            for _ in range(int(self.checkIntervalSec)):
                if self._stopRequested:
                    break
                time.sleep(1)


# =============================================================================
# Web preview -- ALWAYS ON for the whole session (started once in
# initiateCamera(), stopped once in exitSafely()), matching legacy
# PiCamMain.py's startWebPreview()/exitSafely() -- that code has never shown
# the failure below across the same kind of session.
#
# Previously ran ON DEMAND: the MJPEG "lores" encoder only started while a
# client was connected to /stream.mjpg (PreviewManager, reference-counted so
# multiple simultaneous viewers wouldn't double start/stop), to save encode
# resources when nobody was watching. But start_encoder()/stop_encoder()
# both take Picamera2's internal `self.lock` -- the SAME lock every other
# camera call needs, capture_metadata() included (confirmed by reading
# picamera2's own source, not just observed behaviour). A live py-spy dump
# caught the main recording loop permanently deadlocked waiting on that
# lock after a viewer disconnected, which silently killed all further
# recording for the rest of the session with no exception, no log line --
# just an empty .events file and nothing after it. Always-on removes the
# repeated start/stop cycling (and therefore the repeated lock contention)
# entirely; the minor cost is the lores encoder running even when nobody's
# watching, same tradeoff legacy PiCamMain.py already makes.
# =============================================================================

class StreamingOutput(io.BufferedIOBase):
    def __init__(self):
        self.frame = None
        self.buffer = io.BytesIO()
        self.condition = threading.Condition()

    def write(self, buf):
        if buf.startswith(b'\xff\xd8'):
            self.buffer.truncate()
            with self.condition:
                self.frame = self.buffer.getvalue()
                self.condition.notify_all()
            self.buffer.seek(0)
        return self.buffer.write(buf)


class PreviewOutput:
    """Holds the shared StreamingOutput and a reference to the camera object,
    so StreamingHandler can reach frames/config. The preview encoder itself
    is started once in initiateCamera() and stopped once in exitSafely() --
    this class no longer starts/stops anything itself (see the module-level
    comment above for why).
    """

    def __init__(self, cam):
        self.cam = cam
        self.output = StreamingOutput()


# Module-level so initiateCamera() can safely check "is preview enabled"
# even when WebCam_Preview=false and startWebCamServer() (which sets this
# via `global previewManager`) never runs.
previewManager = None


def generateHTML(resolution, ip, userConfig):
    PAGE = """\
    <html>
    <head>
    <title>OpCon PiCamera %s</title>
    </head>
    <body>
    <table width="100%%" align="left">
      <tr>
        <th>RPi IP Address</th>
        <th>Image Resolution</th>
        <th>User Name</th>
        <th>Box Name</th>
        <th>Subject Name</th>
      </tr>
      <tr>
        <td align="center"><font color="000FF">%s</font></td>
        <td align="center"><font color="000FF">%sx%s</font></td>
        <td align="center"><font color="000FF">%s</font></td>
        <td align="center"><font color="000FF">%s</font></td>
        <td align="center"><font color="000FF">%s</font></td>
      </tr>
    </table>
    <p><img src="stream.mjpg" width="%d" height="%d" /></p>
    </body>
    </html>
    """ % (ip, ip, resolution[0], resolution[1], userConfig['Name'], userConfig['Box_Name'],
           userConfig['Subject_Name'], resolution[0], resolution[1])
    return PAGE


class StreamingHandler(server.BaseHTTPRequestHandler):
    def get_frame(self, timeout=10):
        """Wait for the next JPEG frame, up to `timeout` seconds.

        Previously waited with no timeout at all -- if the preview encoder
        ever stalled and stopped producing frames (see the capture_metadata
        timeout note in getGains()), every connected viewer's handler
        thread would block here forever. A live py-spy dump caught exactly
        this: 4 separate stream-request threads all permanently stuck in
        this wait, accumulating with every new/retried connection since
        none of them ever timed out or closed. Returning None on timeout
        lets do_GET() give up on a dead stream and close the connection
        cleanly instead of leaking a thread per stalled viewer.
        """

        with previewManager.output.condition:
            gotFrame = previewManager.output.condition.wait(timeout=timeout)
            frame = previewManager.output.frame if gotFrame else None
        return frame

    def get_page(self):
        # Use the actual configured lores stream size (width, height), not a
        # guessed literal -- a mismatch here is what makes the browser
        # squish/stretch the <img>.
        loresSize = getattr(previewManager.cam, 'loresSize', (640, 360))
        return generateHTML(loresSize, getIP(), userConfig)

    def do_GET(self):
        if self.path == '/':
            self.send_response(301)
            self.send_header('Location', '/index.html')
            self.end_headers()
        elif self.path == '/index.html':
            PAGE = self.get_page()
            content = PAGE.encode('utf-8')
            self.send_response(200)
            self.send_header('Content-Type', 'text/html')
            self.send_header('Content-Length', len(content))
            self.end_headers()
            self.wfile.write(content)
        elif self.path == '/stream.mjpg':
            # No acquire/release here anymore -- the preview encoder is
            # always running (see the module-level comment above
            # PreviewOutput), this handler just reads frames from it.
            try:
                self.send_response(200)
                self.send_header('Age', 0)
                self.send_header('Cache-Control', 'no-cache, private')
                self.send_header('Pragma', 'no-cache')
                self.send_header('Content-Type', 'multipart/x-mixed-replace; boundary=FRAME')
                self.end_headers()
                while True:
                    frame = self.get_frame()
                    if frame is None:
                        logging.warning('Streaming client %s: no frame within timeout, closing connection' %
                                         str(self.client_address))
                        break
                    self.wfile.write(b'--FRAME\r\n')
                    self.send_header('Content-Type', 'image/jpeg')
                    self.send_header('Content-Length', len(frame))
                    self.end_headers()
                    self.wfile.write(frame)
                    self.wfile.write(b'\r\n')
            except Exception as e:
                logging.warning('Removed streaming client %s: %s', self.client_address, str(e))
        else:
            self.send_error(404)
            self.end_headers()


class StreamingServer(socketserver.ThreadingMixIn, server.HTTPServer):
    allow_reuse_address = True
    daemon_threads = True


# =============================================================================
# PtsOutput -- writes H264 data plus a REAL per-frame timestamp for each
# frame, using the camera's own SensorTimestamp metadata converted through
# WallClockAnchor -- not a wall-clock sample taken at write() time (that was
# the precision regression identified in the Pi5 port's PtsOutput). Used by
# recordContinuous(); recordCircular() uses the same anchor + metadata
# approach via FrameTimestampTracker below to keep both modes consistent.
# =============================================================================

class PtsOutput(io.BufferedIOBase):
    """recordContinuous() wraps this in picamera2's FileOutput(self._cont_output)
    to hand it to start_encoder(). FileOutput.fileoutput's setter requires
    isinstance(file, io.BufferedIOBase) for anything that isn't a str/Path,
    raising "RuntimeError: Must pass io.BufferedIOBase" otherwise -- a plain
    object subclass (the previous base class here) fails that check every
    time, regardless of already implementing write()/flush()/close(). Note
    io.RawIOBase does NOT satisfy this -- it's a sibling of BufferedIOBase
    under io.IOBase, not a subclass of it. Only inheriting from
    BufferedIOBase itself passes isinstance(), without changing the calling
    code at all.
    """

    def __init__(self, camera_obj, video_filename, pts_filename):
        super().__init__()
        self.camera_obj = camera_obj
        self.video_output = io.open(video_filename, 'wb')
        self.pts_output = io.open(pts_filename, 'w')
        self.start_time = None

    def writable(self):
        return True

    def write(self, buf):
        self.video_output.write(buf)
        wallTime = self.camera_obj.latestFrameWallTime()
        if wallTime is not None:
            if self.start_time is None:
                self.start_time = wallTime
                self.pts_output.write('%d\n' % int(self.start_time * 1e6))
            self.pts_output.write('%d\n' % int((wallTime - self.start_time) * 1e6))
        return len(buf)

    def flush(self):
        self.video_output.flush()
        self.pts_output.flush()

    def close(self):
        self.video_output.close()
        self.pts_output.close()
        super().close()


class FrameTimestampTracker:
    """Rolling log of (wall-clock time) per encoded frame, fed by
    Picamera2.pre_callback using each request's SensorTimestamp metadata
    converted through WallClockAnchor. Used for both Buffer and Continuous
    mode so .frames means the same thing in either recording mode.
    """

    def __init__(self, anchor, maxlen=100000):
        self.anchor = anchor
        self.maxlen = maxlen
        self._times = []
        self._lock = threading.Lock()
        self._latest = None

    def callback(self, request):
        try:
            meta = request.get_metadata()
            sensorTime_ns = meta.get('SensorTimestamp')
            if sensorTime_ns is None:
                return
            wallTime = self.anchor.monotonic_to_wall(sensorTime_ns / 1e9)
            with self._lock:
                self._latest = wallTime
                self._times.append(wallTime)
                if len(self._times) > self.maxlen:
                    self._times.pop(0)
        except Exception as e:
            logging.debug("FrameTimestampTracker: callback error: %s" % e)

    def latest(self):
        with self._lock:
            return self._latest

    def sliceRange(self, startWall, stopWall):
        """Return the list of frame wall-clock times within [startWall, stopWall]."""

        with self._lock:
            return [t for t in self._times if startWall <= t <= stopWall]

    def lastN(self, n):
        """Return the last n tracked wall-clock times, oldest first.

        Used to give an EXACT count of already-encoded/written frames (see
        TimestampedCircularOutput.writtenFrameCount) their real wall-clock
        times: the last n entries of this tracker's full history correspond
        to the n most recently captured frames, which -- since
        FrameTimestampTracker (pre_callback, capture-time) and the encoder
        process frames 1:1 in order, confirmed with WebCam_Preview off --
        are the same n frames CircularOutput just wrote. This is a COUNT/
        ORDER correspondence, not a "read current shared state" one, so it
        doesn't have the failure mode a single latest()-based anchor did:
        latest() answers "what was captured most recently, right now",
        which is wrong for a frame pulled from the buffer that was captured
        seconds or minutes ago -- confirmed directly on a test clip, whose
        first frame ended up timestamped several seconds AFTER the trigger
        that requested it.
        """

        with self._lock:
            if n <= 0:
                return []
            return list(self._times[-n:])

    def clear(self):
        with self._lock:
            self._times = []


# =============================================================================
# TimestampedCircularOutput -- CircularOutput that counts exactly how many
# frames it actually writes out, so .frames can be built from that many of
# the most recent entries in FrameTimestampTracker's own history.
#
# An earlier version of this class tried to derive each written frame's
# wall-clock time from the encoder's own per-frame `timestamp` argument
# (Encoder._encode() computes it from that exact request's SensorTimestamp
# before calling outputframe()), anchored once via
# FrameTimestampTracker.latest(). That was WRONG and caught by testing: for
# a frame pulled out of the buffer, latest() answers "what was captured
# most recently, right now" -- not "what was this specific, possibly much
# older, buffered frame's own capture time". A test clip's first frame
# ended up timestamped several seconds AFTER the trigger that requested it.
#
# This version doesn't try to answer "what time was frame K captured" from
# inside outputframe() at all -- it just counts how many frames get
# written (self.writtenFrameCount), and _extractBufferClip() asks
# FrameTimestampTracker for its last writtenFrameCount entries afterwards.
# That's a COUNT/ORDER correspondence rather than a "read shared state at
# this instant" one: as long as FrameTimestampTracker (pre_callback,
# capture-time) and the encoder process frames 1:1 in order -- confirmed
# with WebCam_Preview off -- the last N tracked frames ARE the N frames
# CircularOutput just wrote, regardless of how long they sat in the buffer
# first. See FrameTimestampTracker.lastN() for the rest of this reasoning.
#
# Legacy PiCamMain.py's PiCameraCircularIO avoids this problem a different
# way: picamera's PiCameraDequeHack.append() fetches encoder.frame in the
# SAME call that stores the byte chunk -- one atomic step, same buffer, no
# separate stage involved. picamera2 doesn't offer that shortcut (capture
# and encode-complete are genuinely different pipeline stages), which is
# why this class exists instead of doing the same thing directly.
# =============================================================================

class TimestampedCircularOutput(CircularOutput):
    """CircularOutput that counts exactly how many frames it writes to the
    output file, in self.writtenFrameCount.

    Call resetForNextClip() before starting each new clip (mirrors the
    fileoutput setter resetting _firstframe) -- not hooked into the
    fileoutput setter itself to avoid depending on FileOutput/Output's
    exact property implementation, which isn't part of this file.
    """

    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.writtenFrameCount = 0

    def resetForNextClip(self):
        self.writtenFrameCount = 0

    def outputframe(self, frame, keyframe=True, timestamp=None, packet=None, audio=False):
        if audio:
            raise RuntimeError("TimestampedCircularOutput does not support audio")
        with self._lock:
            if self._buffersize == 0:
                return
            self._circular += [(frame, keyframe)]
        if self._fileoutput is not None and self.recording and self.outputtofile:
            if self._firstframe:
                kf = False
                with self._lock:
                    for _ in range(len(self._circular)):
                        frame, kf = self._circular.popleft()
                        if kf:
                            break
                if kf:
                    self._write(frame, timestamp)
                    self._firstframe = False
                    self.writtenFrameCount += 1
            else:
                with self._lock:
                    frame, kf = self._circular.popleft()
                self._write(frame, timestamp)
                self.writtenFrameCount += 1

    def stop(self):
        if not self.recording or self._fileoutput is None:
            return
        with self._lock:
            while self._circular:
                frame, kf = self._circular.popleft()
                if self._firstframe:
                    if kf:
                        self._write(frame)
                        self._firstframe = False
                        self.writtenFrameCount += 1
                else:
                    self._write(frame)
                    self.writtenFrameCount += 1
        self.recording = False
        self._firstframe = False
        self.close()


# =============================================================================
# PiCameraObject
# =============================================================================

# Number of consecutive real triggers that must each find a genuinely
# empty CircularOutput buffer before _extractBufferClip() treats the
# encoder as wedged and recovers it in-process (see _recoverWedgedCamera).
ZERO_BUFFERED_FLUSH_RESTART_THRESHOLD = 3


class PiCameraObject(object):
    """PiCamera class definition (picamera2 / gpiod based).

    See the module docstring at the top of this file for what to change per
    camera type, and for the GPIO v1/v2 API note.
    """

    def __init__(self, camType, resolution=(640, 360), framerate=90, rotation=0,
                 bitrate=2000000, camPin=26, format='h264',
                 gpioChipPath='/dev/gpiochip4', lensPosition=None):

        self.camType = camType
        self.resolution = resolution
        self.framerate = framerate
        self.rotation = rotation
        self.bitrate = bitrate
        self.camPin = camPin
        self.format = format
        # Manual focus distance in diopters (1/metres), e.g. 1.0 = 1m focus
        # distance. Only meaningful/applied on AF-capable sensors (Camera
        # Module 3) -- see configureSensor(). None = leave focus at
        # whatever the camera defaults to (e.g. HQ Camera / Global Shutter
        # Camera's physical lens, which this code never touches).
        self.lensPosition = lensPosition
        self.gainTime = 0
        self.gainThreadRunning = False
        self._recording = False
        signal.signal(signal.SIGHUP, self.signalReceived)
        # TESTING ONLY: `kill -USR1 <pid>` injects a synthetic press-then-
        # release pair into GPIOqueue, exactly like a real Teensy trigger,
        # so buffer/.frames changes can be validated against a real
        # recorded clip without waiting on a live GPIO press. See
        # injectTestTrigger().
        signal.signal(signal.SIGUSR1, self.injectTestTrigger)

        self.recordStart = None
        self.recordStop = None

        self.anchor = WallClockAnchor()
        self.frameTimestamps = FrameTimestampTracker(self.anchor)

        self.camera = Picamera2()
        self._logDetectedCamera()
        self.configureSensor()
        self.camera.pre_callback = self.frameTimestamps.callback

        self.debounce_time = 0.05  # seconds -- see GPIOEdgeWatcher
        self.rawGpioLog = gpioRawLog.RawEdgeLog(
            lambda: os.path.join(self.storagePath, getTimeFormat()) if getattr(self, 'storagePath', None) else None,
            userConfig['Subject_Name'], cameraConfig['Camera_Type'])
        self.gpio = GPIOEdgeWatcher(gpioChipPath, self.camPin, self.anchor, self.frameTimestamps,
                                     debounce_time=self.debounce_time, rawLog=self.rawGpioLog)
        self.GPIOqueue = self.gpio.eventQueue

    def _logDetectedCamera(self):
        try:
            info = Picamera2.global_camera_info()
            logging.debug("Detected camera(s): %s" % info)
        except Exception as e:
            logging.debug("Could not query global_camera_info: %s" % e)

    def configureSensor(self):
        """Build a video configuration for the requested resolution/framerate.

        Camera-agnostic: asks libcamera for a configuration matching the
        requested main-stream size and a target frame duration, rather than
        hard-coding a per-sensor mode table. Also validates the requested
        frame rate is actually achievable on whatever sensor is attached
        (see validateFrameRate) and only sends autofocus controls if the
        attached sensor reports AF support.
        """

        transform = Transform()
        if self.rotation == 180:
            transform = Transform(hflip=True, vflip=True)
        elif self.rotation == 90:
            transform = Transform(hflip=True, transpose=True)
        elif self.rotation == 270:
            transform = Transform(vflip=True, transpose=True)

        frameDuration = int(1e6 // self.framerate)

        # IMPORTANT: validateFrameRate() reads self.camera.sensor_modes, and
        # doing so has a real side effect on this hardware/picamera2 version
        # -- it reconfigures the camera internally while probing each mode,
        # leaving the *active* configuration as a bare preview config with
        # no lores stream (confirmed from picamera.log: three extra
        # "Requesting configuration" entries with 'lores': None appear right
        # after this property is read). So it must run BEFORE the real
        # create_video_configuration()/configure() call below, not after --
        # otherwise the last configuration actually applied to the camera is
        # the mode-probing one, silently dropping the lores stream that the
        # web preview needs, and initiateCamera()'s start_encoder(...,
        # name="lores") fails with "Encode stream lores was not defined".
        self.validateFrameRate()

        # Web preview's <img> tag needs to declare the ACTUAL lores stream
        # size, not a hardcoded guess -- a mismatch here is exactly what
        # makes the browser squish/stretch the stream (this is what
        # happened when the legacy code's rotation-specific [360, 640]
        # literal got carried over here unchanged; see get_page()).
        self.loresSize = (640, 360)

        self._video_config = self.camera.create_video_configuration(
            main={"size": self.resolution, "format": "YUV420"},
            lores={"size": self.loresSize, "format": "YUV420"},
            transform=transform,
            controls={"FrameDurationLimits": (frameDuration, frameDuration)},
        )
        self.camera.configure(self._video_config)

        # Only touch AF controls if this sensor actually supports AF
        # (Camera Module 3 does; HQ Camera and Global Shutter Camera do not).
        # Fixed manual focus, set from Lens_Position in camInfoX.in (diopters,
        # i.e. 1/metres -- 1.0 = 1m focus distance). Leave Lens_Position out
        # of a camInfoX.in entirely to skip setting it (e.g. non-AF sensors,
        # or if you'd rather rely on the camera's own default/last state).
        try:
            if 'AfMode' in self.camera.camera_controls:
                afControls = {"AfMode": 0}  # 0 = manual; adjust here for continuous AF
                if self.lensPosition is not None and 'LensPosition' in self.camera.camera_controls:
                    afControls["LensPosition"] = self.lensPosition
                self.camera.set_controls(afControls)
                logging.debug("configureSensor: AF manual mode, LensPosition=%s" % self.lensPosition)
        except Exception as e:
            logging.debug("configureSensor: AF control not applied: %s" % e)

    def validateFrameRate(self):
        """Warn (not fail) if Camera_FPS isn't achievable at Camera_Resolution
        on the actually-attached sensor. See module docstring for per-camera
        notes on why this varies (e.g. HQ Camera vs Camera Module 3)."""

        try:
            modes = self.camera.sensor_modes
        except Exception as e:
            logging.debug("validateFrameRate: could not read sensor_modes: %s" % e)
            return

        best = None
        for mode in modes:
            w, h = mode.get('size', (0, 0))
            if w >= self.resolution[0] and h >= self.resolution[1]:
                if best is None or mode.get('fps', 0) > best.get('fps', 0):
                    best = mode

        if best is None:
            logging.debug(
                "validateFrameRate: WARNING no sensor mode covers requested "
                "resolution %s; requested Camera_FPS=%d may not be achievable. "
                "sensor_modes=%s" % (self.resolution, self.framerate, modes)
            )
        elif best.get('fps', 0) < self.framerate:
            logging.debug(
                "validateFrameRate: WARNING requested Camera_FPS=%d exceeds "
                "the ~%.1f fps achievable at %s on this sensor (mode %s). "
                "Recording will silently run slower than configured -- this "
                "is the 'sped up video' failure mode, not a crash."
                % (self.framerate, best.get('fps', 0), self.resolution, best.get('size'))
            )
        else:
            logging.debug(
                "validateFrameRate: OK -- Camera_FPS=%d achievable (~%.1f fps "
                "available at %s)" % (self.framerate, best.get('fps', 0), best.get('size'))
            )

    def latestFrameWallTime(self):
        return self.frameTimestamps.latest()

    def setBuffer(self, preEventSaveTime=2, initialWaitTime=10, inactivityTime=2, circularBufferSize=60,
                  maxClipTime=120):
        """Sets camera buffer parameters (same meaning as PiCamMain.py).

        Parameters:
            preEventSaveTime   : Minimum pre-event buffer in sec
            initialWaitTime    : Initial wait time in sec
            inactivityTime     : Second event wait time in sec
            circularBufferSize : Total ring buffer size in sec (converted to
                                  a frame count for picamera2's CircularOutput,
                                  which sizes its buffer in frames, not seconds).
                                  initiateCamera() raises it if needed so one
                                  full maxClipTime clip always fits.
            maxClipTime        : Longest clip in sec; a longer press bout is
                                  saved as consecutive clips of this length.
        """

        self.vidBuffer = preEventSaveTime
        self.T1 = initialWaitTime
        self.T2 = inactivityTime
        self.bufferLen = circularBufferSize
        self.maxClip = maxClipTime

    def setStorage(self, dirPath=None):
        self.root = os.path.realpath('')
        self.gainPath = os.path.join(self.root, 'GainSettings')

        if dirPath is None:
            self.storagePath = os.path.join(self.root, 'Video')
        else:
            self.storagePath = dirPath

        if not os.path.exists(self.storagePath):
            os.makedirs(self.storagePath)

    def setRecordSched(self, dic, file):
        """Set record schedule (Continuous mode only -- unchanged parsing
        logic from PiCamMain.py; Buffer mode remains schedule-independent
        and purely event-driven, per design discussion)."""

        self.recOpt = dic['Record_Schedule'].lower()

        if self.recOpt == 'u':
            self.recordStart = eval(dic['Record_Start'])
            self.recordStop = eval(dic['Record_Stop'])
        elif self.recOpt == 't':
            self.recordStart = list()
            self.recordStop = list()

            try:
                F = open(file, 'r').readlines()
            except IOError:
                logging.debug('* Alarm schedule file not found.')
                return

            st, sp = (list(), list())
            for i, L in enumerate(F):
                if ('Training' in L) and ('SetDailyAlarms' in L) and (L.strip()[0:2] != '//') and (L.strip()[0:1] != '/'):
                    st.append(L)
                    sp.append(F[i + 1])

            for i in range(len(st)):
                t1 = tuple(map(int, (st[i][st[i].find("(") + 1:st[i].find(")")]).split(',')[:2]))
                t2 = tuple(map(int, (sp[i][sp[i].find("(") + 1:sp[i].find(")")]).split(',')[:2]))
                self.recordStart.append(t1)
                self.recordStop.append(t2)

        logging.debug("Record start times: " + str(self.recordStart))
        logging.debug("Record stop  times: " + str(self.recordStop))

    def getTime(self):
        """Return current wall-clock epoch time (used for .events; same
        clock family as .frames via WallClockAnchor, and the same family as
        the Teensy's NTP-synced epoch time in .dat). See WallClockAnchor's
        docstring for why this is local-time-shifted, not true UTC."""

        return self.anchor.now_wall()

    def getGains(self):
        """Get camera gains via picamera2 metadata.

        NOTE: picamera2's control model differs from legacy picamera --
        DigitalGain is an ISP-computed readback (meaningful mainly with AE
        enabled), not an independently settable value the way the old
        digital_gain convergence loop assumed. Gain files carry the same
        9 columns as before (ShSp, ISO, WG1, WG2, AnG, DiG, Rot, FPS, BRate)
        for compatibility, but DiG is now logged/read-back only, not
        iteratively converged toward -- see _applyGainParams.

        capture_metadata() normally blocks until the next completed camera
        request. If the camera's request pipeline ever stalls elsewhere
        (e.g. a stuck preview/streaming encoder starving a shared stream's
        buffers -- seen directly via a live py-spy dump: MainThread stuck
        here for the rest of the session after a viewer connected), that
        wait never returns, which freezes the ENTIRE recordCircular() loop
        -- no more triggers ever get processed, silently, with no exception
        and no log line. Requesting it non-blocking (wait=False) and giving
        the result a bounded timeout means a stalled pipeline can only ever
        cost this one call (falls back to defaults below), never take down
        recording for the rest of the session.
        """

        try:
            job = self.camera.capture_metadata(wait=False)
            meta = job.get_result(timeout=2.0)
        except Exception as e:
            logging.warning("getGains: capture_metadata timed out/failed (%s) -- using default gain values" % e)
            meta = {}

        params = numpy.empty([6, 1])
        params[0] = meta.get('ExposureTime', 0)
        params[1] = int(meta.get('AnalogueGain', 1.0) * 100)  # approximation; picamera2 has no direct ISO readback
        colourGains = meta.get('ColourGains', (1.0, 1.0))
        params[2] = colourGains[0]
        params[3] = colourGains[1]
        params[4] = meta.get('AnalogueGain', 1.0)
        params[5] = meta.get('DigitalGain', 1.0)
        return params

    def resetGains(self):
        logging.debug("Resetting camera to auto mode ...")
        self.camera.set_controls({"AeEnable": True, "AwbEnable": True})

    def _applyGainParams(self, params):
        """Apply exposure/gain params directly (ExposureTime, AnalogueGain,
        ColourGains). No iterative digital-gain convergence loop -- see
        getGains() docstring for why that no longer maps onto picamera2's
        control model. Verifies with a metadata readback and logs actual
        achieved values so any material discrepancy from the requested gain
        file is visible in the log rather than silent."""

        self.resetGains()
        time.sleep(0.5)
        self.camera.set_controls({
            "AeEnable": False,
            "AwbEnable": False,
            "ExposureTime": int(params[0]),
            "AnalogueGain": float(params[4]) if params[4] > 0 else 1.0,
            "ColourGains": (float(params[2]), float(params[3])),
        })
        time.sleep(0.5)

        meta = self.camera.capture_metadata()
        logging.debug(
            "Gains applied. Requested ExposureTime=%d AnalogueGain=%.3f -> "
            "Actual ExposureTime=%d AnalogueGain=%.3f DigitalGain=%.3f"
            % (int(params[0]), float(params[4]), meta.get('ExposureTime', 0),
               meta.get('AnalogueGain', 0.0), meta.get('DigitalGain', 0.0))
        )

    def setGainsParam(self, ShSp, ISO, WG1, WG2, AnG, DiG, Rot, FPS, BRate):
        params = [ShSp, ISO, WG1, WG2, AnG, DiG, Rot, FPS, BRate]

        self.rotation = int(params[6])
        self.framerate = int(params[7])
        if self._recording:
            logging.debug("Cannot load rotation/framerate/bitrate while recording!")
        else:
            self.configureSensor()
            self.bitrate = int(int(params[8]) * 1e6)

        self._applyGainParams(params)

    def loadGainsFile(self):
        """Loads camera gains from most recent file inside /GainSettings folder."""

        try:
            gFiles = [F for F in os.listdir(self.gainPath)
                      if os.path.isfile(os.path.join(self.gainPath, F)) and 'gain-' in F]
        except IOError:
            logging.debug('No gain folder detected. Skipping load gain.')
            return

        if not gFiles:
            return
        gFiles = sorted(gFiles)
        gFile = gFiles[-1:][0]

        gFileT = int(re.findall('[0-9]+', gFile)[0])

        if gFileT > self.gainTime:
            logging.debug('New gain setting file spotted: %s' % gFile)
            time.sleep(0.01)
            self.gainTime = gFileT
            gFilePath = os.path.join(self.gainPath, gFile)
            gFileRef = open(gFilePath)
            reader = csv.reader(gFileRef)
            for row in reader:
                True
            params = [float(i.strip()) for i in row]
        else:
            return

        for i in range(len(gFiles) - 3):
            os.remove(os.path.join(self.gainPath, gFiles[i]))

        self.rotation = int(params[6])
        self.framerate = int(params[7])
        if self._recording:
            logging.debug("Cannot load rotation/framerate/bitrate while recording!")
        else:
            self.configureSensor()
            self.bitrate = int(int(params[8]) * 1e6)

        self._applyGainParams(params)

    def signalReceived(self, sigID, stack):
        logging.debug("A signal received with ID: " + str(sigID))

    def injectTestTrigger(self, sigID, stack):
        """TESTING ONLY -- `kill -USR1 <pid>` on the Pi injects a synthetic
        GPIO press, then a release ~1s later, straight into GPIOqueue in
        the exact same (pinStatus, wallTime, wallTime, frameTime) shape
        GPIOEdgeWatcher normally produces -- recordCircular()'s trigger
        handling can't tell the difference from a real Teensy press. Lets
        _extractBufferClip()/.frames changes be checked against an actual
        recorded clip on demand, without waiting for or depending on real
        hardware/a live trial.
        """
        logging.debug("injectTestTrigger: SIGUSR1 received -- injecting synthetic press")

        def _pressThenRelease():
            for pinStatus in (1, 0):
                wallTime = self.anchor.now_wall()
                frameTime = self.frameTimestamps.latest()
                if frameTime is None:
                    frameTime = wallTime
                self.GPIOqueue.put((pinStatus, wallTime, wallTime, frameTime))
                if pinStatus == 1:
                    time.sleep(1.0)

        threading.Thread(target=_pressThenRelease, daemon=True).start()

    def checkNewGain(self, event):
        while True:
            if event.isSet():
                self.loadGainsFile()
                time.sleep(0.1)

    def setGainThread(self):
        self.gainThreadRunning = True
        logging.debug("Setting camera gain thread.")
        self.gainEvent = threading.Event()
        self.gainThread = threading.Thread(name='CameraGain', target=self.checkNewGain,
                                            args=(self.gainEvent,), daemon=True)
        self.gainThread.start()
        self.gainEvent.set()

    def startWebCamServer(self):
        """Set up the shared preview output/HTTP-handler hookup (HTTP server
        is always listening). The preview encoder itself is started once in
        initiateCamera() -- see the module-level comment above PreviewOutput
        for why this is always-on rather than per-viewer now."""

        global previewManager
        previewManager = PreviewOutput(self)

    def exitSafely(self):
        if self.gainThreadRunning:
            self.gainEvent.clear()
        try:
            if hasattr(self, '_encoder') and self._encoder:
                self.camera.stop_encoder(self._encoder)
        except Exception:
            pass
        try:
            if hasattr(self, '_previewEncoder') and self._previewEncoder:
                self.camera.stop_encoder(self._previewEncoder)
        except Exception:
            pass
        try:
            self.camera.stop()
        except Exception:
            pass
        try:
            self.camera.close()
        except Exception:
            pass
        self._recording = False
        self.gpio.stop()
        self.rawGpioLog.close()

        if cameraConfig['Camera_Type'].lower() == 'slave':
            removeConvertTransferCron()

        # Deliberate stop (SIGTERM) -> no auto-restart; crash/shutdown -> restart
        boxHealth.stop('camera', deliberate=exitInst.exitStatus)

        logging.debug('Program ended with exit signal = ' + str(exitInst.exitStatus))
        logging.debug('Camera code is stopped successfully.')

    # -------------------------------------------------------------------
    # Buffer mode
    # -------------------------------------------------------------------

    def initiateCamera(self):
        """Initiates camera for recording in circular buffer mode.

        iperiod (keyframe/GOP interval, in FRAMES) is set explicitly and
        small rather than left at the V4L2 driver default (~60 frames on
        this hardware). Reason: CircularOutput.outputframe() (picamera2)
        only starts writing once it finds the first keyframe in the ring
        buffer -- everything buffered *before* that keyframe gets popped
        and silently discarded, not written anywhere, every time
        _extractBufferClip() flushes a clip. With the driver default GOP
        and this sensor's actual achieved fps well below the configured
        Camera_FPS (see validateFrameRate()), that default GOP spans
        several REAL seconds, so most of the pre-trigger buffer was being
        thrown away before every extracted clip -- confirmed against a
        20-file sample where extracted clips retained ~40% of their
        intended footage on average. A short, fixed GOP bounds that loss to
        under a second even if the achieved fps changes later.
        """

        # The ring must hold a whole clip (pre-roll + maxClip) plus margin,
        # or a long clip loses its start (60 s x 90 fps = 5400 frames was
        # shorter than one 120 s clip).
        bufferSec = max(self.bufferLen, self.vidBuffer + self.maxClip + 30)
        bufferFrames = max(1, int(bufferSec * self.framerate))
        self._encoder = H264Encoder(bitrate=self.bitrate, iperiod=15)
        self._circular_output = TimestampedCircularOutput(buffersize=bufferFrames)
        self.camera.start()
        self.camera.start_encoder(self._encoder, self._circular_output)
        self._recording = True

        # Watchdog counter for _extractBufferClip()'s wedged-encoder check
        # (see _recoverWedgedCamera()). Reset here so a successful recovery
        # -- which calls initiateCamera() again -- also clears it.
        self._consecutiveZeroBufferedFlushes = 0

        # Web preview (MJPEG "lores" stream) -- always-on for the whole
        # session, started here alongside the main encoder rather than
        # on-demand per viewer (see the module-level comment above
        # PreviewOutput for why). previewManager is only set if
        # WebCam_Preview=true (see startWebCamServer()). Wrapped in
        # try/except so a preview failure can't take down actual recording,
        # which doesn't depend on it.
        self._previewEncoder = None
        if previewManager is not None:
            try:
                self._previewEncoder = MJPEGEncoder()
                self.camera.start_encoder(self._previewEncoder, FileOutput(previewManager.output), name="lores")
            except Exception as e:
                logging.warning("Failed to start web preview encoder: %s" % e)
                self._previewEncoder = None

        logging.debug("Recording initial video buffer ...")
        time.sleep(self.vidBuffer)

    def _recoverWedgedCamera(self):
        """Tear down and re-initiate the encoder in-process (not the
        camera's own configuration -- see below).

        Confirmed on the Slave box: nothing external restarts this script
        if it exits -- no cron @reboot entry, no systemd service, no
        autostart .desktop file. So recovering from a wedged encoder (see
        the watchdog in _extractBufferClip()) has to happen inside the
        running process rather than by exiting and hoping something
        relaunches it, or a wedge would just mean permanent data loss
        until a human happens to notice and restart it manually -- which
        is exactly what let one wedge run for 34+ hours (2026-08-17
        05:00 to 2026-08-19) before being caught.

        Deliberately does NOT call self.camera.close(): unlike exitSafely()
        (a full process exit), self.camera's video configuration is only
        ever set up once, in __init__ -> configureSensor(). close()-ing it
        here would leave the next start() with no configuration applied at
        all. Instead this just cycles start_encoder()/stop_encoder() on the
        existing configured camera object -- initiateCamera() builds a
        brand new H264Encoder + TimestampedCircularOutput each call, which
        is the actual thing that needs replacing.
        """
        logging.warning("_recoverWedgedCamera: encoder appears wedged, attempting in-process restart")
        try:
            self.camera.stop_encoder(self._encoder)
        except Exception as e:
            logging.debug("_recoverWedgedCamera: stop_encoder failed: %s" % e)
        try:
            if getattr(self, '_previewEncoder', None):
                self.camera.stop_encoder(self._previewEncoder)
        except Exception as e:
            logging.debug("_recoverWedgedCamera: stop preview encoder failed: %s" % e)
        try:
            self.camera.stop()
        except Exception as e:
            logging.debug("_recoverWedgedCamera: camera.stop failed: %s" % e)

        self.initiateCamera()
        logging.warning("_recoverWedgedCamera: camera/encoder re-initialized")

    def _purgeIdleBuffer(self, keepSeconds):
        """Trim CircularOutput's buffer down to roughly the last
        keepSeconds of frames. Called periodically while idle (no pending
        GPIO event -- see the wait loop in recordCircular()) so a long gap
        between triggers can't let the buffer grow anywhere near its full
        buffersize cap.

        Why this matters: the one confirmed encoder wedge (2026-08-17
        05:00, Slave box) immediately followed a trigger that flushed the
        buffer at its full 5400-frame cap -- a session's first trigger
        after hours idle. That's the same shape of event
        _extractBufferClip()'s own trim already handles routinely, just at
        ~100x the usual size, in one shot. Keeping the buffer continuously
        small removes that one-shot mega-trim entirely: by the time any
        trigger arrives, there's never more than a few seconds buffered to
        trim in the first place. keepSeconds is chosen by the caller to
        comfortably exceed vidBuffer (the actual pre-roll a trigger needs)
        plus this purge's own call interval, so a trigger landing right
        before the next scheduled purge still finds a full pre-roll.
        """
        try:
            keepFrames = max(1, int(keepSeconds * self.framerate))
            with self._circular_output._lock:
                circ = self._circular_output._circular
                excess = len(circ) - keepFrames
                for _ in range(max(0, min(excess, len(circ)))):
                    circ.popleft()
        except Exception as e:
            logging.debug("_purgeIdleBuffer: could not trim buffer: %s" % e)

    def _extractBufferClip(self, videoFileName, framesFileName, vidStartTime, vidStopTime):
        """Flush the circular buffer to disk and write .frames so that
        entry N is exactly frame N of the delivered video -- not just
        "the frames tracked during [vidStartTime, vidStopTime]".

        Those two are NOT the same thing, confirmed on real recordings:
        - the trim below can deliberately keep a few dozen more buffered
          frames than the requested window needed, as headroom;
        - a trigger landing soon after the previous one's flush can mean
          part of this window was already drained into the PREVIOUS clip,
          so fewer frames are available than the window implies.
        Either way, if .frames just described the intended window instead
        of what's actually in the file, entry N wouldn't line up with
        frame N -- which defeats the actual point of writing .frames at
        all (matching a frame to its peri-event time). So instead this
        reads the per-frame timestamps directly off self._circular_output
        (a TimestampedCircularOutput -- see its class docstring), which
        records a real wall-clock time for every frame it actually writes,
        regardless of the originally requested window.
        """

        # DIAGNOSTIC: how many frames CircularOutput actually has buffered
        # right before we ask it to flush, vs. how many the requested
        # [vidStartTime, vidStopTime] window needs (~vidBuffer seconds of
        # that is pre-trigger). If bufferedFrames is already short of the
        # pre-trigger window's worth of frames here, the loss is happening
        # before flush (buffer not holding the pre-roll) rather than in the
        # flush/keyframe-search step. Remove once the buffer-truncation
        # issue is confirmed fixed.
        try:
            bufferedFrames = len(self._circular_output._circular)
        except Exception as e:
            bufferedFrames = None
            logging.debug("_extractBufferClip: could not read buffer length: %s" % e)
        logging.debug(
            "_extractBufferClip: %s frame(s) buffered before flush "
            "(requested window=%.3fs, vidBuffer=%.1fs)"
            % (bufferedFrames, vidStopTime - vidStartTime, self.vidBuffer)
        )

        # Watchdog: a real trigger landing on a genuinely empty buffer,
        # over and over with no self-recovery, is the exact signature of
        # the encoder having silently wedged at the libcamera/V4L2 level --
        # confirmed on the Slave box on 2026-08-17: one trigger flushed
        # normally (5392 frames), then every trigger from the very next one
        # onward showed 0 buffered, continuously, for 34+ hours, with no
        # exception anywhere (not in this log, not in stderr) to catch. A
        # single 0 is normal (e.g. the first trigger right after process
        # start); it's only CONSECUTIVE zeros across separate real triggers
        # that indicate the encoder stopped delivering frames entirely.
        if bufferedFrames == 0:
            self._consecutiveZeroBufferedFlushes += 1
        else:
            self._consecutiveZeroBufferedFlushes = 0

        if self._consecutiveZeroBufferedFlushes >= ZERO_BUFFERED_FLUSH_RESTART_THRESHOLD:
            logging.warning(
                "_extractBufferClip: %d consecutive zero-buffered flushes -- "
                "recovering wedged encoder" % self._consecutiveZeroBufferedFlushes
            )
            self._recoverWedgedCamera()
            # This clip's own pre-trigger window is unrecoverable (the old
            # encoder never captured it) -- proceed with the fresh one and
            # let the trim/flush below run against whatever the new encoder
            # has managed to buffer since re-init, same as any other clip.
            try:
                bufferedFrames = len(self._circular_output._circular)
            except Exception:
                bufferedFrames = None

        # Trim stale content older than the requested window before
        # flushing. CircularOutput.start()/stop() dumps EVERYTHING
        # currently in the ring, not just [vidStartTime, vidStopTime] --
        # after any long gap since the last trigger (e.g. the first trigger
        # of a new session, after hours idle), the ring can be sitting
        # completely full (up to circularBufferSize seconds old), and that
        # whole backlog would otherwise get dumped into what's supposed to
        # be a few-second clip. CircularOutput's own deque doesn't carry
        # per-frame timestamps, so FrameTimestampTracker's frame count for
        # this same window is used as a proxy for how many of the most
        # recent buffered frames are actually relevant. Headroom is kept
        # small (+60 frames, enough to cover the iperiod=15 keyframe-search
        # discard several times over) rather than doubled -- a wide margin
        # here means the delivered clip contains real, encoded frames that
        # .frames never recorded a timestamp for, which throws off any
        # fps computed from .frames vs. the encoded frame count (confirmed:
        # an earlier 2x margin here made convertAndTransfer.py compute
        # ~185fps for a true ~90fps clip and play it back at ~2x speed).
        neededFrames = len(self.frameTimestamps.sliceRange(vidStartTime, vidStopTime))
        if neededFrames > 0 and bufferedFrames is not None:
            keepFrames = neededFrames + 60
            excess = bufferedFrames - keepFrames
            if excess > 0:
                try:
                    with self._circular_output._lock:
                        circ = self._circular_output._circular
                        for _ in range(min(excess, len(circ))):
                            circ.popleft()
                    logging.debug(
                        "_extractBufferClip: trimmed %d stale frame(s) from buffer "
                        "(needed~%d, kept~%d)" % (excess, neededFrames, keepFrames)
                    )
                except Exception as e:
                    logging.debug("_extractBufferClip: could not trim stale buffer content: %s" % e)

        # TimestampedCircularOutput counts exactly how many frames it
        # actually writes out (see its class docstring for why this counts
        # rather than tries to timestamp each frame itself). The keyframe
        # search inside outputframe()/stop() still discards non-keyframe
        # frames when starting a new clip (unavoidable -- H264 can't start
        # decoding mid-GOP), but the count only increments for frames that
        # actually get written, so it's exact regardless of how many got
        # dropped there.
        self._circular_output.resetForNextClip()
        self._circular_output.fileoutput = videoFileName
        self._circular_output.start()
        time.sleep(0.1)
        self._circular_output.stop()

        writtenCount = self._circular_output.writtenFrameCount
        logging.debug(
            "_extractBufferClip: %d frame(s) actually flushed to %s"
            % (writtenCount, os.path.basename(videoFileName))
        )
        # The last writtenCount entries of FrameTimestampTracker's full
        # history -- not sliceRange(vidStartTime, vidStopTime) -- are what
        # actually matches the video frame-for-frame (see the docstring
        # above and FrameTimestampTracker.lastN()).
        frameTimes = self.frameTimestamps.lastN(writtenCount)
        try:
            with open(framesFileName, 'w') as tfile:
                if frameTimes:
                    t0 = frameTimes[0]
                    tfile.write('%d\n' % int(t0 * 1e6))
                    for t in frameTimes:
                        tfile.write('%d\n' % int((t - t0) * 1e6))
                else:
                    # no tracked frames at all (e.g. tracker just started) --
                    # fall back to a single start-time entry rather than
                    # writing nothing
                    tfile.write('%d\n' % int(vidStartTime * 1e6))
        except Exception as e:
            logging.warning("Failed to write frames file: %s" % e)

    def _beginClip(self, startTime):
        """Create the .events file (header line) for a new clip starting at
        startTime (s) and set the clip's file names. Returns the clip name."""

        fname = "%s_v%d-%05d" % (userConfig['Subject_Name'], self.framerate, int(startTime) % 86400)
        dname = getTimeFormat()
        pname = os.path.join(self.storagePath, dname)
        if not os.path.exists(pname):
            os.makedirs(pname)
        self.timeFileName = os.path.join(pname, ''.join([fname, '.events']))
        self.videoFileName = os.path.join(pname, ''.join([fname, '.', self.format]))
        self.framesFileName = os.path.join(pname, ''.join([fname, '.frames']))

        with open(self.timeFileName, 'w') as timeFile:
            params = tuple(self.getGains())
            params = params + (self.rotation, self.framerate, int(self.bitrate / 1e6))
            timeFile.write("%d, %d, %1.3f, %1.3f, %1.3f, %1.3f, %d, %d, %1.1f\n" % params)
        return fname

    def recordCircular(self):
        """Start camera recording in circular mode. Extracts a clip around
        each GPIO trigger event from the circular buffer."""

        self.initiateCamera()

        try:
            recordFlag = 0
            lastGPIOtime = 0
            eventLog = ''
            startTime = None
            logging.debug("Waiting for trigger ...")

            # Idle-buffer purge: periodically trim CircularOutput down to
            # roughly vidBuffer's worth while no trigger is pending, so a
            # long gap between sessions can't let it silently fill all the
            # way to its buffersize cap (see _purgeIdleBuffer()'s
            # docstring). keepSeconds includes margin for this interval
            # itself, so a trigger landing right before the next scheduled
            # purge still has a full vidBuffer of real pre-roll available.
            idlePurgeIntervalSec = 5.0
            idleBufferKeepSec = self.vidBuffer + idlePurgeIntervalSec + 2.0
            lastIdlePurgeTime = self.getTime()
            preRoll = self.vidBuffer

            while True:
                while self.GPIOqueue.empty():
                    # Bout still running after maxClip seconds: flush it now
                    # and carry on in a new clip. The flush empties the ring,
                    # so the next clip starts right where this one ended (the
                    # first keyframe after it -- iperiod=15, <0.2 s).
                    if recordFlag != 0 and (self.getTime() - startTime) > self.maxClip:
                        with open(self.timeFileName, 'a') as timeFile:
                            timeFile.write(eventLog)
                        eventLog = ''
                        vidStartTime = camStartTime - preRoll
                        vidStopTime = self.getTime()
                        self._extractBufferClip(self.videoFileName, self.framesFileName,
                                                 vidStartTime, vidStopTime)
                        stamp = datetime.datetime.now().strftime('%H:%M:%S')
                        logging.debug("%s: Saved %s (%d seconds, split: bout continues)\n" %
                                      (stamp, fname, round(vidStopTime - vidStartTime)))

                        prevName = fname
                        camStartTime = vidStopTime
                        startTime = vidStopTime
                        preRoll = 0
                        fname = self._beginClip(startTime)
                        logging.debug("%s: Begin %s (continues %s)" % (stamp, fname, prevName))

                    if ((recordFlag == 1 and (self.getTime() - lastGPIOtime) > self.T1) or
                        (recordFlag == 2 and (self.getTime() - lastGPIOtime) > self.T2)):

                        with open(self.timeFileName, 'a') as timeFile:
                            timeFile.write(eventLog)
                        vidStartTime = camStartTime - preRoll
                        if recordFlag == 1:
                            vidStopTime = lastGPIO[1] + self.T1
                        elif recordFlag == 2:
                            vidStopTime = lastGPIO[1] + self.T2

                        duration = round(vidStopTime - vidStartTime)

                        self._extractBufferClip(self.videoFileName, self.framesFileName,
                                                 vidStartTime, vidStopTime)
                        logging.debug("%s: Saved %s (%d seconds)\n" %
                                      (datetime.datetime.now().strftime('%H:%M:%S'), fname, duration))

                        recordFlag = 0
                        eventLog = ''

                    # Only between bouts. Running this while a clip was open
                    # cut every clip down to its last ~10 s (verified on .137,
                    # 2026-12-09: "Saved ... (383 seconds)" held 950 frames).
                    now = self.getTime()
                    if recordFlag == 0 and now - lastIdlePurgeTime >= idlePurgeIntervalSec:
                        self._purgeIdleBuffer(idleBufferKeepSec)
                        lastIdlePurgeTime = now

                    time.sleep(5e-4)
                    if exitInst.exitStatus:
                        raise Exception('An exit signal received by OS.')

                lastGPIO = self.GPIOqueue.get()

                if recordFlag == 0 and lastGPIO[0] % 2 == 1:
                    (camStartTime, startTime) = lastGPIO[1:3]
                    lastGPIOtime = lastGPIO[2]
                    preRoll = self.vidBuffer

                    fname = self._beginClip(startTime)
                    logging.debug("%s: Begin %s" % (datetime.datetime.now().strftime('%H:%M:%S'), fname))
                    recordFlag = 1

                elif recordFlag == 1 and lastGPIO[0] % 2 == 0:
                    lastGPIOtime = lastGPIO[2]
                    recordFlag = 2

                else:
                    lastGPIOtime = lastGPIO[2]

                # Column 2 = frameTime (index 3, frame-matched -- used by
                # the analysis pipeline only to look up the corresponding
                # .frames line). Column 3 = wallTime (index 1, the true raw
                # edge time) -- matches legacy PiCamMain.py's .events layout
                # (camTime, then piTime/epoch) that read_video_data.py's
                # camera_time/epoch_time parsing assumes. epoch_time MUST be
                # the precise raw edge time since it drives the press/video
                # alignment fit (robust_align); frameTime is quantized to
                # the nearest already-captured frame and can lag under
                # capture drops, so it must not be the alignment column.
                eventLog += "%d, %.6f, %.6f\n" % (lastGPIO[0], lastGPIO[3], lastGPIO[1])

        except KeyboardInterrupt:
            logging.debug("User interrupted the program.")

        except Exception as e:
            logging.debug('EXCEPTION HAPPENED.')
            logging.debug('Error : %s: %s \n' % ((e.__class__, e)))

        finally:
            self.exitSafely()

    # -------------------------------------------------------------------
    # Continuous mode
    # -------------------------------------------------------------------

    def recordSchedule(self):
        # Chunk_Period in camInfoX.in is in MILLISECONDS (e.g. 30000 = 30s
        # chunks). Defaults to 10000ms (10s) if unset, which is the exact
        # value this was hardcoded to before -- so any camInfoX.in without
        # Chunk_Period behaves identically to before.
        self.contPeriod = int(cameraConfig.get('Chunk_Period', 10000)) / 1000.0
        self.startSec = [i[0] * 3600 + i[1] * 60 for i in self.recordStart]
        self.stopSec = [i[0] * 3600 + i[1] * 60 for i in self.recordStop]

    def checkTime(self):
        now = self.getTime() % 86400
        for (start, stop) in zip(self.startSec, self.stopSec):
            diff = stop - start
            sig = int((1 - diff / abs(diff)) / 2)
            if sig and now < start and now < stop:
                now = now + 24 * 3600
            stop = stop + 24 * 3600 * sig

            if now >= start and now < stop:
                return True
        return False

    def recordContinuous(self, deleteQuietChunks=True):
        """Continuous recording, schedule-gated (Record_Schedule/Record_Start
        /Record_Stop or the Training alarms in SetInitialAlarms.h decide
        when this runs), split into Chunk_Period-sized files.

        deleteQuietChunks=True (Recording_Mode 'C'): a chunk with no GPIO
        event nearby gets deleted ~2.1s after being saved -- the original
        Continuous mode behaviour, keeping only chunks near real activity.

        deleteQuietChunks=False (Recording_Mode 'F', "Full continuous"):
        every chunk for the whole scheduled session is kept, regardless of
        GPIO activity -- for when you want the complete session recorded,
        not just clips around events.
        """

        self.recordSchedule()
        self.recordingStatus = False
        self._cont_encoder = None
        self._cont_output = None
        self.camera.start()
        self._recording = True

        try:
            eventLog = ''
            startTime = None
            checkDelete = None
            deleteName = None
            lastEvent = None

            if not self.checkTime():
                logging.debug("Waiting for alarm ...")
            while True:
                while self.GPIOqueue.empty():
                    startFlag = not self.recordingStatus and self.checkTime()
                    stopFlag = self.recordingStatus and not self.checkTime()
                    splitFlag = (self.recordingStatus and self.checkTime() and
                                 self.getTime() % self.contPeriod < 0.5 and
                                 self.getTime() - startTime > 2)

                    if deleteQuietChunks and checkDelete is not None and self.getTime() - checkDelete > 2.1:
                        if eventLog == '':
                            for f in glob.glob(deleteName + '*'):
                                logging.debug("removed " + f)
                                os.remove(f)
                        checkDelete = None
                        deleteName = None

                    if stopFlag or splitFlag:
                        with open(timeFileName, 'a') as timeFile:
                            timeFile.write(eventLog)
                        if deleteQuietChunks and (lastEvent is None or lastEvent < startTime - 2.1):
                            checkDelete = self.getTime()
                            deleteName = fPathNoExt

                        eventLog = ''
                        logging.debug("%s: Saved %s (%d seconds)\n" %
                                      (datetime.datetime.now().strftime('%H:%M:%S'), fname,
                                       self.getTime() - startTime))
                        if stopFlag:
                            if self._cont_encoder:
                                self.camera.stop_encoder(self._cont_encoder)
                                self._cont_encoder = None
                            if self._cont_output:
                                self._cont_output.close()
                                self._cont_output = None
                            self.recordingStatus = False
                            logging.debug("Stopped recording.")
                            logging.debug("Waiting for alarm ...")

                    if startFlag or splitFlag:
                        startTime = self.getTime()
                        fname = "%s_v%d-%05d" % (userConfig['Subject_Name'], self.framerate,
                                                  int(startTime) % 86400)
                        dname = getTimeFormat()
                        pname = os.path.join(self.storagePath, dname)
                        fPathNoExt = os.path.join(pname, fname)
                        if not os.path.exists(pname):
                            os.makedirs(pname)
                        timeFileName = os.path.join(pname, ''.join([fname, ".events"]))
                        videoFileName = os.path.join(pname, ''.join([fname, '.', self.format]))
                        framesFileName = os.path.join(pname, ''.join([fname, ".frames"]))
                        eventLog = ''

                        if splitFlag and self._cont_encoder:
                            self.camera.stop_encoder(self._cont_encoder)
                            if self._cont_output:
                                self._cont_output.close()

                        self._cont_output = PtsOutput(self, videoFileName, framesFileName)
                        self._cont_encoder = H264Encoder(bitrate=self.bitrate)
                        self.camera.start_encoder(self._cont_encoder, FileOutput(self._cont_output))
                        if not splitFlag:
                            logging.debug("Started recording.")
                        self.recordingStatus = True

                        logging.debug("%s: Begin %s" %
                                      (datetime.datetime.now().strftime('%H:%M:%S'), fname))

                        with open(timeFileName, 'w') as timeFile:
                            params = tuple(self.getGains())
                            params = params + (self.rotation, self.framerate, float(self.bitrate) / 1e6)
                            timeFile.write("%d, %d, %1.3f, %1.3f, %1.3f, %1.3f, %d, %d, %1.1f\n" % params)

                    if self.recordingStatus:
                        time.sleep(5e-4)
                    else:
                        time.sleep(1)

                    if exitInst.exitStatus:
                        raise Exception('An exit signal received by OS.')

                lastGPIO = self.GPIOqueue.get()
                lastEvent = lastGPIO[2]
                # Column 2 = frameTime (index 3, frame-matched -- used by
                # the analysis pipeline only to look up the corresponding
                # .frames line). Column 3 = wallTime (index 1, the true raw
                # edge time) -- matches legacy PiCamMain.py's .events layout
                # (camTime, then piTime/epoch) that read_video_data.py's
                # camera_time/epoch_time parsing assumes. epoch_time MUST be
                # the precise raw edge time since it drives the press/video
                # alignment fit (robust_align); frameTime is quantized to
                # the nearest already-captured frame and can lag under
                # capture drops, so it must not be the alignment column.
                eventLog += "%d, %.6f, %.6f\n" % (lastGPIO[0], lastGPIO[3], lastGPIO[1])

        except KeyboardInterrupt:
            logging.debug("User interrupted the program.")

        except Exception as e:
            logging.debug('EXCEPTION HAPPENED.')
            logging.debug('Error : %s: %s \n' % ((e.__class__, e)))

        finally:
            self.exitSafely()


# =============================================================================
# Main
# =============================================================================

if __name__ == "__main__":

    parser = argparse.ArgumentParser()
    parser.add_argument("-f", "--file", help='Name of camera setting file', type=str)
    parser.add_argument("-d", "--debug", help='Logging debug output option [1: Log File, 0:Screen]', default=1, type=int)
    parser.add_argument("-v", "--verbose", help='Verbose state [0 | 1]', default=1, type=int)
    args = parser.parse_args()

    global exitInst
    exitInst = safeExit()

    removeFDir('/home/pi/picamera.log')

    if args.debug:
        logging.basicConfig(filename='/home/pi/picamera.log', level=logging.DEBUG,
                             format='(%(threadName)-9s) %(message)s')
    else:
        logging.basicConfig(level=logging.DEBUG, format='(%(threadName)-9s) %(message)s')

    userConfig = getUserConfig('userInfo.in', '=')
    # RPi_Pass/WD_Pass/WD_Email were pulled out of userInfo.in into their own
    # gitignored file (same shared value fleet-wide, kept out of version
    # control) -- merged back into userConfig here so every existing
    # userConfig['RPi_Pass']/['WD_Pass']/['WD_Email'] read below still works
    # unchanged. See README.md Tag 012 / CHANGELOG.md.
    userConfig.update(getUserConfig('wdCred.in', '='))
    cameraConfig = getUserConfig(args.file, '=')

    logging.debug('Picamera code started on [' + cameraConfig['Camera_Type'] + ']'
                  + '[' + cameraConfig['RPi_IP'] + ']: ' + getTimeFormat(withTime=True, dash=True))

    # Slave cameras never get convertAndTransfer.py scheduled by MainCode.py
    # (that only runs -- and crontabs itself -- on the Master Pi), so add it
    # here instead. Master is untouched: MainCode.py already manages its own
    # convertAndTransfer.py cron entry there.
    if cameraConfig['Camera_Type'].lower() == 'slave':
        addConvertTransferCron(userConfig)

    # Install health-check crons; restart this camera if it dies or the Pi reboots
    boxHealth.start('camera')

    # Same reasoning: the Slave's wall clock has no equivalent of Master's
    # NTP-based Teensy sync pinning it to the same time reference, so it can
    # drift independently -- a likely contributor to .dat/.events epoch
    # mismatches. Sync it here (directly from Master, not NTP -- see
    # syncTimeFromMaster()'s docstring), before PiCameraObject() (and
    # therefore WallClockAnchor) is constructed. Master is untouched -- its
    # own Pi clock is left to the OS's NTP client as before.
    if cameraConfig['Camera_Type'].lower() == 'slave':
        syncTimeFromMaster(userConfig)

    cam1 = PiCameraObject(
        camType=cameraConfig['Camera_Type'],
        resolution=eval(cameraConfig['Camera_Resolution']),
        framerate=int(cameraConfig['Camera_FPS']),
        rotation=int(cameraConfig['Camera_Rotation']),
        bitrate=int(cameraConfig['Camera_Bitrate']),
        camPin=int(cameraConfig['Camera_Pin']),
        format=cameraConfig['Camera_Format'],
        lensPosition=float(cameraConfig['Lens_Position']) if 'Lens_Position' in cameraConfig else None,
    )

    cam1.setRecordSched(cameraConfig, 'SetInitialAlarms.h')
    cam1.setStorage(cameraConfig['RPi_Video_Dir'])
    cam1.loadGainsFile()

    if cameraConfig['WebCam_Preview'].lower() == 'true':
        logging.debug('Picamera web preview started on: ' + cameraConfig['RPi_IP'] + ":" + cameraConfig['Stream_Port'])
        cam1.startWebCamServer()
        streamingPort = ('', int(cameraConfig['Stream_Port']))
        piCamStreamServer = StreamingServer(streamingPort, StreamingHandler)
        streamingThread = threading.Thread(name='CameraWebServer', target=piCamStreamServer.serve_forever, daemon=True)
        streamingThread.start()

    cam1.setGainThread()

    # Background storage monitor -- warns (throttled email) before the SD
    # card / video drive fills up. Thresholds configurable in userInfo.in;
    # falls back to sensible defaults if not set.
    storageMonitor = StorageMonitor(
        userConfig,
        checkPath=cameraConfig.get('RPi_Video_Dir', '/'),
        thresholdPct=float(userConfig.get('Storage_Fill_Threshold', 85)),
        intervalSec=int(userConfig.get('Storage_Check_Interval_Sec', 600)),
        cooldownSec=int(userConfig.get('Storage_Notify_Cooldown_Sec', 86400)),
    )
    storageMonitor.start()

    # Background staleness watchdog -- catches a fully wedged camera
    # pipeline (frame capture itself stopped, not just the encoder) by
    # watching FrameTimestampTracker, and reboots to recover since that's
    # the only fix confirmed to work on this class of wedge. See
    # CameraStalenessWatchdog's docstring for the incident this responds
    # to. Thresholds configurable in userInfo.in; sensible defaults if not
    # set.
    cameraWatchdog = CameraStalenessWatchdog(
        cam1,
        userConfig,
        staleThresholdSec=float(userConfig.get('Camera_Stale_Threshold_Sec', 60)),
        checkIntervalSec=float(userConfig.get('Camera_Watchdog_Check_Interval_Sec', 10)),
        rebootCooldownSec=float(userConfig.get('Camera_Watchdog_Reboot_Cooldown_Sec', 900)),
    )
    cameraWatchdog.start()

    # PreSessionTimeSyncer (pull: Slave watches its own schedule and SSHes
    # into Master) is disabled -- superseded by MainCode.py's
    # SYNC_SLAVE_PI_WITH_MASTER_CLOCK, where Master now PUSHES the sync to
    # this Pi shortly before each session instead (see syncSlavePiClock()
    # in MainCode.py). Running both would fire independently, on two
    # separate schedules, for no benefit -- they'd both just be pulling
    # toward the same Master reference. The class definition itself is left
    # in place (not deleted) in case Master-driven push ever needs a Slave-
    # side fallback (e.g. if SYNC_SLAVE_PI_WITH_MASTER_CLOCK is turned off,
    # or Master can't reach this Pi) -- just re-enable this block to bring
    # it back.
    # if cameraConfig['Camera_Type'].lower() == 'slave' and cam1.recordStart:
    #     preSessionSyncer = PreSessionTimeSyncer(userConfig, cam1, cam1.recordStart)
    #     preSessionSyncer.start()

    if not exitInst.exitStatus:
        if cameraConfig['Recording_Mode'].lower() == 'b':
            logging.debug("Recording in circular buffer mode.")
            cam1.setBuffer(preEventSaveTime=2, initialWaitTime=10, inactivityTime=2, circularBufferSize=60)
            cam1.recordCircular()
        elif cameraConfig['Recording_Mode'].lower() == 'c':
            logging.debug("Recording in continuous mode.")
            cam1.recordContinuous()
        elif cameraConfig['Recording_Mode'].lower() == 'f':
            logging.debug("Recording in full continuous mode (whole session, no quiet-chunk deletion).")
            cam1.recordContinuous(deleteQuietChunks=False)

    try:
        while not exitInst.exitStatus:
            time.sleep(0.5)
    except KeyboardInterrupt:
        logging.debug("Program ended.")
    finally:
        storageMonitor.stop()
