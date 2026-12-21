#! /usr/bin/python3

import datetime
import gzip
import logging
import os
import shutil
import subprocess
import time
import netifaces


VERBOSE_TRANSFER_LOG = False
LOG_PROGRESS_EVERY = 25


def _summarizeList(items, maxItems=8):
    if not items:
        return "[]"

    sample = [str(eachItem) for eachItem in items[:maxItems]]

    if len(items) > maxItems:
        sample.append("... (%d more)" % (len(items) - maxItems))

    return "[" + ", ".join(sample) + "]"


def getEffectiveLogsDir(configuredLogDir, subjectName):
    logDir = configuredLogDir.strip()

    if not logDir:
        return "CtLogs"

    normalized = os.path.normpath(logDir)
    dirParts = normalized.split(os.sep)

    if dirParts and dirParts[-1] == subjectName:
        parentDir = os.path.dirname(normalized)
        return parentDir if parentDir else "CtLogs"

    return normalized


def compressOlderLogs(logDir, keepRecent=3):
    if not os.path.isdir(logDir):
        return

    try:
        logFiles = [os.path.join(logDir, fileName) for fileName in os.listdir(logDir) if fileName.endswith(".log")]
        logFiles = sorted(logFiles, key=os.path.getmtime, reverse=True)
    except Exception as e:
        logPrint("compressOlderLogs: could not list logs in %s: %s" % (logDir, e))
        return

    for logFile in logFiles[keepRecent:]:
        gzPath = logFile + ".gz"

        if os.path.exists(gzPath):
            continue

        try:
            with open(logFile, "rb") as source, gzip.open(gzPath, "wb", compresslevel=6) as target:
                shutil.copyfileobj(source, target)

            os.remove(logFile)
            logPrint("compressOlderLogs: compressed %s" % os.path.basename(logFile), prynt=False)

        except Exception as e:
            logPrint("compressOlderLogs: failed to compress %s: %s" % (logFile, e), prynt=False)


def getUserConfig(fileName, splitterChar):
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


def getLocalIP():
    """Return this box's own eth0 IP address, or None if it can't be read."""

    try:
        return netifaces.ifaddresses('eth0')[netifaces.AF_INET][0]['addr']
    except Exception:
        return None


def findOwnCameraConfig(userInfo, defaultFile="camInfoM.in"):
    """Find which camInfoX.in belongs to THIS box, by matching userInfo.in's
    Camera_N entries (e.g. "Camera_2 = [10.36.22.139 ; camInfoS.in]")
    against this machine's own IP. Falls back to defaultFile (camInfoM.in)
    if nothing matches -- e.g. single-camera boxes, or if the local IP
    can't be read. This lets one shared userInfo.in work correctly on every
    camera's own RPi, Master or Slave, without deploying a different
    userInfo.in per box.
    """

    localIP = getLocalIP()
    if not localIP:
        logPrint("findOwnCameraConfig: could not read local IP; defaulting to %s" % defaultFile)
        return defaultFile

    for key in userInfo:
        if key.lower().startswith("camera_") and key[-1:].isdigit():
            raw = userInfo[key].strip()
            if raw.startswith("[") and raw.endswith("]"):
                raw = raw[1:-1]
            parts = [p.strip() for p in raw.split(";")]
            if len(parts) == 2 and parts[0] == localIP:
                logPrint("findOwnCameraConfig: matched %s (%s) to local IP %s" % (key, parts[1], localIP))
                return parts[1]

    logPrint("findOwnCameraConfig: no Camera_N entry matched local IP %s; defaulting to %s" % (localIP, defaultFile))
    return defaultFile


def logPrint(text, prynt=True):
    logging.debug(text)

    if prynt:
        print()
        print(text)


def mountFs(ip, fsDest, mountTo, creds, exitOnFail, remount):
    def isMountPoint(path):
        cmd = "mountpoint %s" % path
        subClient = subprocess.Popen(cmd, shell=True, stdout=subprocess.PIPE)
        subOut = subClient.communicate()

        if "is a mountpoint" in subOut[0].decode("utf-8").lower():
            return True

        return False
    def unmount(path):
        cmd = "sudo umount %s" % path

        try:
            logPrint("mountFs: unmount: remounting %s" % path)
            subprocess.run(cmd, shell=True)

        except Exception as e:
            logPrint("mountFs: unmount: failed to unmount:\n%s" % cmd)


    if isMountPoint(mountTo):
        logPrint("mountFs: NAS already mounted")

        if remount:
            unmount(mountTo)
            mountFs(ip, fsDest, mountTo, creds, exitOnFail, remount=False)

        return

    cmd = "sudo mount -t cifs //%s/%s %s -o credentials=%s" %\
           (ip, fsDest, mountTo, creds)

    subprocess.run(cmd, shell=True)
    files = os.listdir(mountTo)

    if isMountPoint(mountTo):
        logPrint("mountFs: mounted NAS to %s" % mountTo)
        return

    else:
        logPrint("mountFs: FAILED to mount NAS:\n%s" % cmd)

        if exitOnFail:
            exit()


def findAllFiles(exts, paths, subjectName=None):
    def findFiles(exts, path):
        foundFiles = []
        skippedSubject = 0

        if not os.path.exists(path):
            logPrint("findFiles: path does not exist:\n%s" % path)
            return []

        for root, dirs, files in os.walk(path):
            for file in files:
                isExt = any([file.endswith(ext) for ext in exts])
                isDirIgnore = any([dirname.startswith("_") for dirname in root.split("/")])
                isFileIgnore = file.startswith("_")
                isSubjectIgnore = subjectName is not None and not file.startswith(subjectName)

                if isExt and not isDirIgnore and not isFileIgnore and not isSubjectIgnore:
                    foundFiles.append(os.path.join(root, file))
                elif isExt and not isDirIgnore and not isFileIgnore and isSubjectIgnore:
                    skippedSubject += 1

        if skippedSubject > 0:
            logPrint("findFiles: skipped %d file(s) not matching subject name '%s' in %s" % (skippedSubject, subjectName, path))

        return foundFiles


    allFiles = []

    for path in paths:
        allFiles += findFiles(exts, path)

    logPrint("findAllFiles: found %d file(s)" % len(allFiles))

    if allFiles:
        logPrint("findAllFiles: sample files: %s" % _summarizeList(allFiles))

    return allFiles


def findLatest(files, exts):
    latest = {}
    logPrint("findLatest: finding latest files")

    try:
        latest = {ext: sorted([file if os.path.splitext(file)[1][1:] == ext else None for file in files], key=lambda x: os.path.getmtime(x) if x else -1)[-1] for ext in exts}
        logPrint("findLatest: found latest files:\n%s" % latest)

    except Exception as e:
        logPrint("findLatest: FAILED to find the latest files:\n%s" % e)

    return latest


def realFpsFromFramesFile(h264File):
    """Compute the clip's true achieved fps: the smaller of (a) .frames'
    own entry count and (b) the real encoded frame count counted directly
    from the .h264 stream, divided by the real wall-clock span .frames
    covers.

    Neither count alone is reliable on its own:
    - .frames' entry count can run ~2x HIGHER than what's actually encoded
      (seen while WebCam_Preview was on -- looked like one tracker callback
      per output stream rather than one per captured frame).
    - the raw stream's frame count can run HIGHER than .frames' count too,
      in the other direction: _extractBufferClip() keeps a small margin of
      extra buffered frames beyond the requested window (so the flush can't
      undershoot), and those margin frames were never given a .frames
      timestamp at all.
    Either direction inflates a naive frameCount/span computation and tells
    ffmpeg to play the clip back faster than it should. Taking the smaller
    of the two counts -- effectively "how many frames can we actually
    account for with a real timestamp" -- is robust to both. .frames' time
    SPAN (first-to-last timestamp) is trusted as-is in both cases; only the
    frame count is in question. Returns None (caller falls back to the
    configured fps) if either the .frames file or the frame count can't be
    obtained.
    """
    framesPath = os.path.splitext(h264File)[0] + ".frames"

    try:
        with open(framesPath) as f:
            offsets = [int(line.strip()) for line in f.readlines()[1:] if line.strip()]

        if len(offsets) < 2:
            return None

        spanSeconds = offsets[-1] / 1e6
        if spanSeconds <= 0:
            return None

        probeCmd = [
            "ffprobe", "-v", "error", "-select_streams", "v:0",
            "-count_frames", "-show_entries", "stream=nb_read_frames",
            "-of", "csv=p=0", h264File,
        ]
        result = subprocess.run(probeCmd, capture_output=True, text=True, timeout=30)
        rawFrameCount = int(result.stdout.strip())

        frameCount = min(len(offsets), rawFrameCount)

        return frameCount / spanSeconds if frameCount > 0 else None

    except Exception:
        return None


def convertVideo(file, fps, keepSource=False):
    newFile = os.path.splitext(file)[0] + ".mp4"

    # -r must be an INPUT option (before -i), not an output option after
    # it. Raw .h264 carries no packet timestamps ("Timestamps are unset in
    # a packet for stream 0" from ffmpeg), and with -c:v copy an output -r
    # never reaches the muxer -- it silently falls back to a hardcoded
    # 30fps regardless of what's requested. Confirmed by direct testing:
    # the old '-framerate %s -i ... -c:v copy -r %s' form always produced
    # a file timed at 30fps no matter what fps value was passed in, which
    # is why delivered videos played back in slow motion once the real
    # achieved fps rose above 30 (e.g. after disabling WebCam_Preview).
    #
    # Use the clip's own real achieved fps (from realFpsFromFramesFile)
    # rather than the configured Camera_FPS when available, since that's
    # what actually matches the footage; fall back to the configured value
    # otherwise so this can't break conversion outright.
    # userInfo/camInfo values are always strings (plain-text config parser,
    # no type conversion) -- realFpsFromFramesFile() returns a real float
    # when it succeeds, but the "fps" fallback is the raw config string, and
    # "%.3f" % "<a string>" raises TypeError. That exception was previously
    # getting silently swallowed by specificTransfer()/transfer()'s bare
    # "except: continue", so every clip whose .frames companion was already
    # gone (the common case for anything not converted same-day, since
    # .frames/.events transfer and get locally deleted independently of --
    # and usually faster than -- video conversion) silently failed to
    # convert at all, with no visible reason.
    useFps = float(realFpsFromFramesFile(file) or fps)

    # -analyzeduration/-probesize (input options, before -i): a raw .h264
    # elementary stream carries no container/duration info, so ffmpeg has to
    # probe forward into the actual bytes to find an SPS NAL (which carries
    # frame width/height) before it can even open the stream. The defaults
    # are tuned for normal muxed files and can be too small for some of
    # these clips -- seen failing with "could not find codec parameters ...
    # unspecified size" / "output file #0 does not contain any stream" on
    # otherwise-valid Slave (picamera2) recordings, with ffmpeg's own error
    # message suggesting exactly this fix. Doesn't help a genuinely
    # truncated/headerless file (still fails, now for a real reason), but
    # costs nothing for files that do have a valid SPS just past the
    # default probe window.
    cmd = "ffmpeg -analyzeduration 100M -probesize 100M -r %.3f -i %s -c:v copy %s -y" % (useFps, file, newFile)

    if not keepSource:
        cmd += " && rm %s" % file

    try:
        logPrint("convertVideo: converting:\n%s" % cmd)
        subProc = subprocess.Popen(cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        subOut, subErr = subProc.communicate()
        subOut = subOut.decode("utf-8").lower()
        subErr = subErr.decode("utf-8").lower()

        if subProc.returncode != 0:
            print("asdf")
            raise Exception("ffmpeg failed with return code %d" % subProc.returncode)

        if "exception" in subOut or "exception" in subErr or "unexpected" in subOut or "unexpected" in subErr:
            raise Exception("rror detected in FFmpeg output")

        return newFile

    except Exception as e:
        logPrint("convertVideo: FAILED to convert:\n%s\n%s\n%s\n%s" % (cmd, e, subOut, subErr))
        raise Exception("failed to convert video")


def transfer(files, dest, latest, userInfo, fps=None, skipLatest=False, keepSource=False):
    logPrint("transfer: started convert and transfer")
    transferred = []
    dailyDirCreated = False

    for index, file in enumerate(files, 1):
        ext = os.path.splitext(file)[1][1:]

        if skipLatest and file == latest[ext]:
            logPrint("tranfer: latest file, ignored:\n%s" % file)
            continue

        if ext == "h264":
            try:
                file = convertVideo(file, fps, keepSource)

            except:
                logPrint("transfer: skipping\n%s" % file)
                continue

            if file is None:
                continue

            ext = "mp4"

        extDest = os.path.join(dest, userInfo["Experiment_Name"], userInfo["Box_Name"], userInfo["Subject_Name"])
        extDest = os.path.join(extDest, ext)

        # cmd = "sudo rsync %s %s" % (file, os.path.join(file, extDest))
        cmd = "sudo rsync %s %s" % (file, extDest)

        try:
            if VERBOSE_TRANSFER_LOG or index <= 3 or index % LOG_PROGRESS_EVERY == 0:
                logPrint("transfer: moving file %d/%d" % (index, len(files)))
            subprocess.run(cmd, shell=True)
            transferred.append((file, extDest))

        except Exception as e:
            logPrint("transfer: FAILED to copy:\n%s\n%s" % (cmd, e))

    logPrint("transfer: moved %d file(s)" % len(transferred))

    if transferred:
        logPrint("transfer: sample rsync cmd(s): %s" % _summarizeList(transferred))

    return transferred


def specificTransfer(files, dest, latest, userInfo, camInfo=None, fps=None, skipLatest=False, keepSource=False):
    transferred = []
    isSlave = bool(camInfo) and camInfo.get('Camera_Type', 'Master').lower() == 'slave'

    for index, file in enumerate(files, 1):
        ext = os.path.splitext(file)[1][1:]

        if skipLatest and latest[ext] == file:
            logPrint("specificTransfer: latest file, ignored:\n%s" % file)
            continue

        if ext == "h264":
            try:
                file = convertVideo(file, fps, keepSource)

            except:
                logPrint("specificTransfer: skipping\n%s" % file)
                continue

            ext = "mp4"

        if ext == "events" or ext == "frames" or ext == "mp4":
            extDest = os.path.join(dest, userInfo["Experiment_Name"], userInfo["Box_Name"], userInfo["Subject_Name"])
            if isSlave:
                # Keep the Slave camera's footage in its own top-level folder,
                # a sibling of Video (not nested inside it), so Master and
                # Slave footage never land mixed together, e.g.:
                #   .../Rasmalai/Video          <- Master
                #   .../Rasmalai/VideoSlavePi   <- Slave
                extDest = os.path.join(extDest, "VideoSlavePi", os.path.basename(os.path.dirname(file))) + "/"
            else:
                extDest = os.path.join(extDest, "Video", os.path.basename(os.path.dirname(file))) + "/"

            if not os.path.exists(extDest):
                os.makedirs(extDest)
        else:
            # extDest = dest
            extDest = os.path.join(dest, userInfo["Experiment_Name"], userInfo["Box_Name"], userInfo["Subject_Name"])
            # Create the folder and end with '/': for a new ext (e.g. gpio) the
            # folder doesn't exist yet, and rsync would otherwise create a
            # FILE named after the ext and overwrite it on every run.
            extDest = os.path.join(extDest, ext) + "/"
            if not os.path.exists(extDest):
                os.makedirs(extDest)

        cmd = "sudo rsync %s %s" % (file, extDest)

        try:
            if VERBOSE_TRANSFER_LOG or index <= 3 or index % LOG_PROGRESS_EVERY == 0:
                logPrint("specificTransfer: moving file %d/%d" % (index, len(files)))
            subprocess.run(cmd, shell=True)
            transferred.append((file, extDest))

        except Exception as e:
            logPrint("transfer: FAILED to copy:\n%s\n%s" % (cmd, e))

    logPrint("specificTransfer: moved %d file(s)" % len(transferred))

    if transferred:
        logPrint("specificTransfer: sample rsync cmd(s): %s" % _summarizeList(transferred))

    return transferred


def makeDirs(exts, mountPoint):
    dailyDirPath = str(datetime.datetime.now().date())
    dailyDirPath = os.path.join(mountPoint, dailyDirPath)

    if not os.path.exists(dailyDirPath):
        logPrint("makeDirs: creating daily dir + ext tree")
        os.makedirs(dailyDirPath)

    for ext in exts:
        ext = "mp4" if ext == "h264" else ext
        extDirPath = os.path.join(dailyDirPath, ext)

        if not os.path.exists(extDirPath):
            try:
                os.makedirs(extDirPath)

            except Exception as e:
                logPrint("makeDirs: FAILED to create ext dir: %s\n%s" % (extDirPath, e))

    return dailyDirPath


def deleteMoved(transferred, latest, keepLatest=True):
    logPrint("deleteMoved: deleting moved files")

    for file, dest in transferred:
        if keepLatest and file in latest.values():
            logPrint("deleteMoved: is the latest file, skipping:\n%s" % file)
            continue

        cmd = "sudo rm %s" % file

        try:
            subprocess.run(cmd, shell=True)

        except Exception as e:
            logPrint("deleteMoved: FAILED to delete:\n%s\n%s" % (cmd, e))


def transferCodesRunFolder(mountpoint, userInfo, localPath="/home/pi/codes_run"):
    """
    Syncs the /home/pi/codes_run folder (a fresh code backup created at the
    start of every run by MainCode.py's backupCodeFolder()) to the NAS at
    <mountpoint>/<Experiment_Name>/<Box_Name>/codes_run, then deletes the
    local copy -- but only once the sync has actually succeeded, so a failed
    transfer (e.g. NAS unreachable) never loses the only backup.
    """
    if not os.path.exists(localPath):
        return

    dest = os.path.join(mountpoint, userInfo["Experiment_Name"], userInfo["Box_Name"], "codes_run")

    if not os.path.exists(dest):
        os.makedirs(dest)

    cmd = "sudo rsync -a %s/ %s/" % (localPath, dest)

    try:
        logPrint("transferCodesRunFolder: syncing:\n%s" % cmd)
        result = subprocess.run(cmd, shell=True)

        if result.returncode == 0:
            logPrint("transferCodesRunFolder: sync succeeded, deleting local folder:\n%s" % localPath)
            subprocess.run("sudo rm -rf %s" % localPath, shell=True)
        else:
            logPrint("transferCodesRunFolder: FAILED to sync (return code %d), keeping local folder:\n%s" % (result.returncode, cmd))

    except Exception as e:
        logPrint("transferCodesRunFolder: FAILED to sync:\n%s\n%s" % (cmd, e))


def verify(transferred):
    for source, dest in transferred:
        file = os.path.basename(source)
        files = os.listdir(dest)
        logPrint("verify: found %s in %s: %s (dest has %d file(s))" % (file, dest, file in files, len(files)))



def main():
    global VERBOSE_TRANSFER_LOG
    global LOG_PROGRESS_EVERY

    # read config files
    userInfo = getUserConfig("userInfo.in", "=")
    # Auto-detect which camInfoX.in belongs to THIS box (Master or Slave) by
    # matching userInfo.in's Camera_N entries against this box's own IP --
    # every camera's RPi gets a full copy of every camInfoX.in file, so
    # hardcoding "camInfoM.in" here would make a Slave box's
    # convertAndTransfer.py read the MASTER's settings (wrong Camera_Type,
    # wrong resolution/fps, etc.) instead of its own.
    camConfigFile = findOwnCameraConfig(userInfo)
    camInfo = getUserConfig(camConfigFile, "=")

    # initialise log file
    logsDir = getEffectiveLogsDir(userInfo.get("Logs_Dir", "CtLogs"), userInfo["Subject_Name"])
    if not os.path.exists(logsDir):
        os.makedirs(logsDir)

    dateTime = (str(datetime.datetime.now().date()) + "_" + str(datetime.datetime.now().time())[:-7]).replace(":", "-")
    logFileBase = "%s_%s" % (userInfo["Subject_Name"], dateTime)
    logging.basicConfig(filename="%s.log" % os.path.join(logsDir, logFileBase), format="%(asctime)s > %(message)s\n")
    logger = logging.getLogger()
    logger.setLevel(logging.DEBUG)
    logPrint("main: START @ %s" % time.ctime())
    logPrint("main:\nuserInfo:\n%s\n\ncamInfo:\n%s" % (userInfo, camInfo))

    exts = [ext.strip() for ext in userInfo["File_Exts"].split(",")]
    lookInPaths = [path.strip() for path in userInfo["Look_In_Paths"].split(",")]
    mountpoint = userInfo["Mountpoint"]
    onlySubjectName = userInfo.get("Transfer_only_subject_name", "False").lower() == "true"
    subjectNameFilter = userInfo["Subject_Name"] if onlySubjectName else None
    VERBOSE_TRANSFER_LOG = userInfo.get("Transfer_Log_Verbose", "False").lower() == "true"
    compressOldLogs = userInfo.get("Compress_Old_Transfer_Logs", "True").lower() == "true"

    try:
        LOG_PROGRESS_EVERY = max(1, int(userInfo.get("Transfer_Log_Progress_Every", "25")))
    except Exception:
        LOG_PROGRESS_EVERY = 25

    try:
        keepRecentLogs = max(1, int(userInfo.get("Keep_Recent_Transfer_Logs", "3")))
    except Exception:
        keepRecentLogs = 3

    if compressOldLogs:
        compressOlderLogs(logsDir, keepRecentLogs)

    if userInfo["Transfer_Enabled"].lower() == "false":
        logPrint("main: automated transfer not enabled")
        exit()

    remountNas = userInfo["Remount"].lower() == "true"

    mountFs(ip=userInfo["Nas_Ip"],
             fsDest=userInfo["Destination_In_Fs"],
             mountTo=mountpoint,
             creds=userInfo["Nas_Creds"],
             exitOnFail=False,
             remount=remountNas)

    # Sync /home/pi/codes_run (this run's code backup, see MainCode.py's
    # backupCodeFolder()) to the NAS and delete it locally once transferred.
    # Independent of the per-extension transfer below, so it still runs even
    # if no .dat/.events/etc. files are found this time.
    transferCodesRunFolder(mountpoint, userInfo)

    allFiles = findAllFiles(exts, lookInPaths, subjectName=subjectNameFilter)

    if len(allFiles) == 0:
        logPrint("main: no files found for transfer")
        return

    latest = findLatest(allFiles, exts)
    skipLatest = userInfo["Skip_Latest"].lower() == "true"
    specificDirs = userInfo["Specific_Dests"].lower() == "true"
    dailyDir = makeDirs(exts, mountpoint) if not specificDirs else None
    dest = mountpoint if specificDirs else dailyDir

    # Convert/transfer .h264 files before anything else. convertVideo()'s
    # fps computation reads the clip's .frames companion, which normally
    # gets transferred (and, if Delete_Moved, deleted locally) independently
    # of -- and usually well before -- video conversion gets to it. If
    # frames/events go first, any .h264 that doesn't finish converting in
    # the same run permanently loses access to its real achieved fps once
    # its .frames sibling is gone, and falls back to the coarse configured
    # Camera_FPS for good. Doing video first means every .h264 processed in
    # this run still has its .frames sibling on disk while being converted.
    h264Files = [f for f in allFiles if f.endswith(".h264")]
    otherFiles = [f for f in allFiles if not f.endswith(".h264")]

    if not specificDirs:
        transferredVideo = transfer(h264Files, dest, latest, userInfo, camInfo["Camera_FPS"], skipLatest) if h264Files else []
        transferredRest = transfer(otherFiles, dest, latest, userInfo, camInfo["Camera_FPS"], skipLatest) if otherFiles else []
    else:
        transferredVideo = specificTransfer(h264Files, dest, latest, userInfo, camInfo, camInfo["Camera_FPS"], skipLatest) if h264Files else []
        transferredRest = specificTransfer(otherFiles, dest, latest, userInfo, camInfo, camInfo["Camera_FPS"], skipLatest) if otherFiles else []

    transferred = transferredVideo + transferredRest

    time.sleep(10)
    verify(transferred)

    if userInfo["Delete_Moved"].lower() == "true":
        keepLatest = userInfo["Keep_Latest"].lower() == "true"
        deleteMoved(transferred, latest, keepLatest)


if __name__ == "__main__":
    try:
        main()

    except Exception as e:
        logPrint("main: error:\n%s" % e)
