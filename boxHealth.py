#!/usr/bin/python3
"""
boxHealth.py -- automatic health checks for an OpCon box Pi (Master or Slave).

All health-check code lives in this one file, so MainCode.py and the camera
scripts only need a couple of calls each:

    import boxHealth
    boxHealth.start('maincode')                                 # MainCode.py
    boxHealth.start('camera')                                   # PiCamMain*.py, at startup
    boxHealth.stop('camera', deliberate=exitInst.exitStatus)    # PiCamMain*.py, exitSafely()

start() (re)installs the cron file /etc/cron.d/opcon-health and records that
the program is expected to be running. Cron then runs this file directly:

    python3 boxHealth.py check    every 5 min   restart a camera that died; alert if
                                                MainCode is gone after a reboot
    python3 boxHealth.py panel    03:45 daily   restart the LXDE taskbar (lxpanel leaks
                                                300-540 MB and starves the camera)
    python3 boxHealth.py hourly   hourly        one line of vitals -> ~/boxHealth.log
    python3 boxHealth.py daily    04:15 daily   disk-space alert; trim runaway logs

By hand:

    python3 boxHealth.py status   print vitals and what 'check' would do (changes nothing)
    python3 boxHealth.py forget   stop auto-restarting the camera / alerting on MainCode

Why /etc/cron.d and not the pi user's crontab: MainCode.py and the camera
scripts replace that crontab ("| crontab -") and delete it ("crontab -r"),
which is why a camera @reboot entry never survived there. convertAndTransfer.py
stays where it is (MainCode.py / camera scripts manage it).

When is the camera "expected" to run? start('camera') writes a flag file;
stop('camera') removes it only for a deliberate stop (SIGTERM from
GetJobResult.py / RemoteJobSubmission.py while the Pi is NOT shutting down).
A reboot, power cut, OOM kill or crash leaves the flag, so 'check' restarts
the camera. MainCode.py can only be killed with SIGKILL (it ignores SIGTERM),
so it gets no stop hook: its flag records the boot it started in, and 'check'
alerts once if the Pi has rebooted since and MainCode is not running. MainCode
is NOT restarted automatically -- a restart recompiles and re-uploads the
Teensy, which resets training to stage 0.

Email policy: only when automatic recovery failed or a person must act, and at
most one email of each kind per box per day.

Must stay Python 3.5 compatible (Master Pi 3Bs run Raspbian 9 / Python 3.5.3):
no f-strings, no subprocess.run(capture_output=/text=).
"""

import os
import sys
import time
import json
import shlex
import fcntl
import smtplib
import base64
import socket
import subprocess
import email.mime.text

CODE_DIR = os.path.dirname(os.path.abspath(__file__))
HOME = '/home/pi'
STATE_DIR = os.path.join(HOME, '.boxHealth')
LOG_FILE = os.path.join(HOME, 'boxHealth.log')
CRON_FILE = '/etc/cron.d/opcon-health'           # no '.' allowed in cron.d names
OLD_CRON_FILES = ['/etc/cron.d/lxpanel-restart']  # hand-installed 2026-12-03, replaced by 'panel'

MAX_CAMERA_RESTARTS_PER_HOUR = 3   # more than this = something a restart can't fix
BOOT_SETTLE_SEC = 90               # don't touch the camera in the first 90 s after boot
MAINCODE_ALERT_AFTER_BOOT_SEC = 300
ALERT_COOLDOWN_SEC = 86400         # one email per kind per day
DISK_ALERT_PCT = 85
# Only logs written in append mode can be trimmed in place safely. log.out /
# log2.out are written through a plain '>' redirect, so trimming them would
# leave a sparse hole -- they're reported in 'hourly' instead.
TRIM_LOGS = [os.path.join(HOME, f) for f in ('rsynclog.txt', 'picamera.log', 'transfer.log', 'opcon_rsync.log')] + [LOG_FILE]
TRIM_ABOVE_BYTES = 20 * 1024 * 1024
TRIM_KEEP_BYTES = 2 * 1024 * 1024


# ---------------------------------------------------------------- helpers

def log(msg):
    try:
        with open(LOG_FILE, 'a') as f:
            f.write('%s %s\n' % (time.strftime('%Y-%m-%d %H:%M:%S'), msg))
    except Exception:
        pass


def _readJson(path, default=None):
    try:
        with open(path) as f:
            return json.load(f)
    except Exception:
        return default


def _writeJson(path, data):
    os.makedirs(STATE_DIR, exist_ok=True)
    tmp = path + '.tmp'
    with open(tmp, 'w') as f:
        json.dump(data, f)
    os.replace(tmp, path)


def _flagPath(name):
    return os.path.join(STATE_DIR, name + '.json')


def _bootId():
    with open('/proc/sys/kernel/random/boot_id') as f:
        return f.read().strip()


def _uptime():
    with open('/proc/uptime') as f:
        return float(f.read().split()[0])


def _cmd(args, timeout=10):
    """Run a command, return its stdout ('' on any failure). Never blocks
    longer than timeout -- vcgencmd can hang forever when the GPU firmware
    is stuck (seen on Se 2026-12-03), so a timed-out child is abandoned."""
    try:
        p = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        out, _ = p.communicate(timeout=timeout)
        return out.decode('utf-8', 'replace').strip()
    except subprocess.TimeoutExpired:
        try:
            p.kill()
        except Exception:
            pass
        return 'TIMEOUT'
    except Exception:
        return ''


def _pids(script):
    """PIDs of python processes running `script` (matched on the exact file
    name, so ssh/bash command lines that merely mention it don't count)."""
    me = os.getpid()
    found = []
    for d in os.listdir('/proc'):
        if not d.isdigit() or int(d) == me:
            continue
        try:
            with open('/proc/%s/cmdline' % d, 'rb') as f:
                args = f.read().split(b'\0')[:3]
        except (IOError, OSError):
            continue
        if any(os.path.basename(a.decode('utf-8', 'replace')) == script for a in args):
            found.append(int(d))
    return found


def _rssMB(pid):
    try:
        with open('/proc/%d/status' % pid) as f:
            for line in f:
                if line.startswith('VmRSS:'):
                    return int(line.split()[1]) // 1024
    except Exception:
        pass
    return -1


def _meminfoMB(key):
    with open('/proc/meminfo') as f:
        for line in f:
            if line.startswith(key + ':'):
                return int(line.split()[1]) // 1024
    return -1


def _shuttingDown():
    return _cmd(['systemctl', 'is-system-running'], timeout=5) == 'stopping'


def _getConfig(fileName):
    """Same parser as MainCode.py's getUserConfig()."""
    cfg = {}
    try:
        with open(os.path.join(CODE_DIR, fileName)) as f:
            for line in f:
                line = line.split('#')[0].strip()
                if '=' in line:
                    k, v = line.split('=', 1)
                    cfg[k.strip()] = v.strip()
    except Exception:
        pass
    return cfg


def _alert(kind, subject, message):
    """Email the box owner, at most once per `kind` per ALERT_COOLDOWN_SEC."""
    sent = _readJson(os.path.join(STATE_DIR, 'alerts.json'), {})
    now = time.time()
    if now - sent.get(kind, 0) < ALERT_COOLDOWN_SEC:
        log('alert %s suppressed (already sent in the last 24 h): %s' % (kind, subject))
        return
    cfg = _getConfig('userInfo.in')
    cfg.update(_getConfig('wdCred.in'))
    if cfg.get('Enable_Email', '').lower() != 'true':
        log('alert %s not emailed (Enable_Email is not True): %s' % (kind, subject))
        return
    try:
        password = ''
        parts = cfg.get('WD_Pass', '').split('|||')
        if len(parts) == 2:   # same "count|||encoded" format as MainCode.py
            enc = parts[1].encode()
            for _ in range(int(parts[0])):
                enc = base64.b64decode(enc)
            password = enc.decode()
        body = ''.join(['Hello ', cfg.get('Name', ''), ',\n\n', message, '\n\n',
                        'Box: ', cfg.get('Box_Name', '?'), '   Subject: ', cfg.get('Subject_Name', '?'), '\n',
                        'Pi: ', socket.gethostname(), ' ', _cmd(['hostname', '-I']), '\n',
                        'Time: ', time.strftime('%Y-%m-%d %H:%M:%S'), '\n\n',
                        '-boxHealth.py (max one email of this kind per day)'])
        msg = email.mime.text.MIMEText(body)
        msg['Subject'] = '%s in box: %s' % (subject, cfg.get('Box_Name', '?'))
        msg['From'] = cfg['WD_Email']
        msg['To'] = cfg['Email']
        port = int(cfg['WD_SMTP_Port'])
        if cfg.get('WD_SSL', '').lower() == 'true':
            s = smtplib.SMTP_SSL(cfg['WD_SMTP'], port, timeout=20)
        else:
            s = smtplib.SMTP(cfg['WD_SMTP'], port, timeout=20)
        s.ehlo()
        if password:
            s.login(cfg['WD_Email'], password)
        s.sendmail(cfg['WD_Email'], cfg['Email'], msg.as_string())
        s.close()
        sent[kind] = now
        _writeJson(os.path.join(STATE_DIR, 'alerts.json'), sent)
        log('alert %s emailed: %s' % (kind, subject))
    except Exception as e:
        log('alert %s FAILED to send (%s): %s' % (kind, e, subject))


# ------------------------------------------------- called by the programs

def _cronText():
    run = 'pi cd %s && /usr/bin/python3 boxHealth.py' % CODE_DIR
    out = '>>%s 2>&1' % LOG_FILE
    return '\n'.join([
        '# Installed by boxHealth.py (OpCon) -- edit boxHealth.py, not this file.',
        'PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin',
        '*/5 * * * * %s check  %s' % (run, out),
        '45 3 * * *  %s panel  %s' % (run, out),
        '10 * * * *  %s hourly %s' % (run, out),
        '15 4 * * *  %s daily  %s' % (run, out),
        ''])


def installCrons():
    text = _cronText()
    try:
        with open(CRON_FILE) as f:
            if f.read() == text:
                return
    except (IOError, OSError):
        pass
    p = subprocess.Popen(['sudo', '-n', 'tee', CRON_FILE], stdin=subprocess.PIPE,
                         stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    _, err = p.communicate(text.encode(), timeout=10)
    if p.returncode != 0:
        raise RuntimeError('could not write %s: %s' % (CRON_FILE, err.decode().strip()))
    subprocess.call(['sudo', '-n', 'chmod', '644', CRON_FILE])
    for old in OLD_CRON_FILES:
        if os.path.exists(old):
            subprocess.call(['sudo', '-n', 'rm', '-f', old])
    log('installed %s' % CRON_FILE)


def start(name):
    """Install the health crons and record that `name` should be running.
    Never raises: a health-check problem must not stop an experiment."""
    try:
        installCrons()
    except Exception as e:
        log('start(%s): cron install failed: %s' % (name, e))
    try:
        _writeJson(_flagPath(name), {'cwd': os.getcwd(), 'argv': sys.argv,
                                     'boot': _bootId(), 'started': time.time()})
        log('%s started (pid %d): %s' % (name, os.getpid(), ' '.join(sys.argv)))
    except Exception as e:
        log('start(%s): could not write flag: %s' % (name, e))


def stop(name, deliberate):
    """Call on the program's way out. Only a deliberate stop on a running
    system clears the flag; anything else leaves it so 'check' restarts it."""
    try:
        if not deliberate:
            log('%s exited on its own (error) -- will be restarted' % name)
        elif _shuttingDown():
            log('%s stopped by system shutdown -- will be restarted after boot' % name)
        else:
            if os.path.exists(_flagPath(name)):
                os.remove(_flagPath(name))
            log('%s stopped deliberately -- auto-restart off until next start' % name)
    except Exception as e:
        log('stop(%s) failed: %s' % (name, e))


# ------------------------------------------------------------ cron jobs

def _cameraState():
    """(flag, script, pids, why) -- why is None if 'check' should restart it."""
    flag = _readJson(_flagPath('camera'))
    if not flag:
        return None, None, [], 'not expected to run (no start flag)'
    script = os.path.basename(flag['argv'][0])
    pids = _pids(script)
    if pids:
        return flag, script, pids, 'running'
    if _uptime() < BOOT_SETTLE_SEC:
        return flag, script, pids, 'just booted, next check will restart it'
    return flag, script, pids, None


def _launchCamera(flag):
    """Same launch command RemoteJobSubmission.py uses."""
    cmd = ('cd %s || exit 1; mv -f %s/log2.out %s/log2_old.out 2>/dev/null; '
           'PYTHONUNBUFFERED=1 nohup %s </dev/null >%s/log2.out 2>&1 &') % (
        shlex.quote(flag['cwd']), HOME, HOME,
        ' '.join(shlex.quote(a) for a in flag['argv']), HOME)
    subprocess.Popen(cmd, shell=True, start_new_session=True)


def checkCamera():
    flag, script, pids, why = _cameraState()
    if why is not None:
        return
    path = os.path.join(STATE_DIR, 'camera_restarts.json')
    now = time.time()
    recent = [t for t in _readJson(path, []) if now - t < 3600]
    if len(recent) >= MAX_CAMERA_RESTARTS_PER_HOUR:
        log('camera down, NOT restarting: already restarted %d times in the last hour' % len(recent))
        _alert('camera-gave-up', 'Camera keeps stopping',
               'The camera (%s) has stopped %d times in the last hour and automatic '
               'restarts are not fixing it. It will be retried at most %d times an hour. '
               'Check the camera, its ribbon cable and ~/picamera.log, then redeploy.'
               % (script, len(recent) + 1, MAX_CAMERA_RESTARTS_PER_HOUR))
        return
    _launchCamera(flag)
    recent.append(now)
    _writeJson(path, recent)
    log('camera %s was not running -> restarted (%d in the last hour)' % (script, len(recent)))


def checkMainCode():
    flag = _readJson(_flagPath('maincode'))
    if not flag or flag.get('boot') == _bootId() or _pids('MainCode.py'):
        return
    if _uptime() < MAINCODE_ALERT_AFTER_BOOT_SEC:
        return
    log('Pi rebooted while MainCode.py was running; MainCode.py is not running now')
    _alert('maincode-reboot', 'MainCode not running after reboot',
           'This Pi restarted (power cut, freeze or watchdog reboot) while an experiment '
           'was running, and MainCode.py is not running now -- no behaviour data is being '
           'logged. It is not restarted automatically because that would re-upload the '
           'Teensy code and reset training to stage 0. Please redeploy the box with '
           'RemoteJobSubmission.py.')
    os.remove(_flagPath('maincode'))   # one alert per reboot


def check():
    os.makedirs(STATE_DIR, exist_ok=True)
    with open(os.path.join(STATE_DIR, 'check.lock'), 'w') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except (IOError, OSError):
            return   # previous check still running
        checkCamera()
        checkMainCode()


def panel():
    """Restart lxpanel on every desktop session (HDMI :0, VNC :1, ...). Open
    windows are not affected. lxsession does NOT respawn lxpanel by itself
    (tested on Pd 2026-12-03), so relaunch it explicitly."""
    if not _cmd(['pgrep', '-x', 'lxpanel']):
        return   # Pi4 / bookworm desktops don't run lxpanel
    subprocess.call(['pkill', '-x', 'lxpanel'])
    time.sleep(2)
    n = 0
    for pid in _cmd(['pgrep', '-x', 'lxsession']).split():
        try:
            with open('/proc/%s/environ' % pid, 'rb') as f:
                env = dict(kv.split(b'=', 1) for kv in f.read().split(b'\0') if b'=' in kv)
        except (IOError, OSError):
            continue
        display = env.get(b'DISPLAY', b'').decode()
        if display:
            e = dict(os.environ, DISPLAY=display, XAUTHORITY=os.path.join(HOME, '.Xauthority'))
            subprocess.Popen(['lxpanel', '--profile', 'LXDE-pi'], env=e, start_new_session=True,
                             stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL)
            n += 1
    log('panel: restarted lxpanel on %d desktop(s), MemAvailable now %d MB'
        % (n, _meminfoMB('MemAvailable')))


def vitals():
    st = os.statvfs('/')
    disk = 100 - 100 * st.f_bavail // max(st.f_blocks, 1)
    try:
        with open('/sys/class/thermal/thermal_zone0/temp') as f:
            temp = int(f.read()) / 1000.0
    except Exception:
        temp = -1
    parts = ['up=%.1fh' % (_uptime() / 3600),
             _cmd(['vcgencmd', 'get_throttled'], timeout=5) or 'throttled=?',
             'temp=%.1fC' % temp,
             'memAvail=%dMB' % _meminfoMB('MemAvailable'),
             'swapFree=%dMB' % _meminfoMB('SwapFree'),
             'disk=%d%%' % disk]
    for script in ('PiCamMain.py', 'PiCamMain_picamera2.py', 'MainCode.py'):
        pids = _pids(script)
        if pids:
            parts.append('%s=%dMB' % (script.split('.')[0], _rssMB(pids[0])))
    for p in (os.path.join(CODE_DIR, 'log.out'), os.path.join(HOME, 'log2.out')):
        if os.path.exists(p) and os.path.getsize(p) > TRIM_ABOVE_BYTES:
            parts.append('%s=%dMB' % (os.path.basename(p), os.path.getsize(p) // 1048576))
    return disk, ' '.join(parts)


def hourly():
    log('vitals ' + vitals()[1])


def daily():
    disk, _ = vitals()
    # PiCamMain_picamera2.py has its own StorageMonitor email -- don't double up.
    if disk >= DISK_ALERT_PCT and not _pids('PiCamMain_picamera2.py'):
        _alert('disk', 'SD card nearly full',
               'The SD card is %d%% full. Videos are only removed from the Pi once '
               'convertAndTransfer.py has copied them to the NAS, so check that the '
               'daily transfer is working (see its log) before the card fills up.' % disk)
    for path in TRIM_LOGS:
        try:
            size = os.path.getsize(path)
        except OSError:
            continue
        if size > TRIM_ABOVE_BYTES:
            # copy the tail back into the SAME file (same inode), so a program
            # still appending to it keeps working; sudo because some are root's
            q = shlex.quote(path)
            subprocess.call(['sudo', '-n', 'sh', '-c',
                             'tail -c %d %s > %s.trim && cat %s.trim > %s && rm -f %s.trim'
                             % (TRIM_KEEP_BYTES, q, q, q, q, q)])
            log('daily: trimmed %s from %d MB to its last %d MB'
                % (path, size // 1048576, TRIM_KEEP_BYTES // 1048576))


def status():
    print('vitals : ' + vitals()[1])
    print('cron   : %s' % ('installed' if os.path.exists(CRON_FILE) else 'NOT installed (%s)' % CRON_FILE))
    flag, script, pids, why = _cameraState()
    print('camera : %s%s' % (why or 'NOT running -> check would restart it now',
                             (' [%s pid %s]' % (script, pids[0])) if pids else ''))
    mc = _readJson(_flagPath('maincode'))
    if not mc:
        print('maincode: not expected to run (no start flag)')
    elif _pids('MainCode.py'):
        print('maincode: running')
    elif mc.get('boot') == _bootId():
        print('maincode: not running, stopped during this boot (deliberate kill) -> no alert')
    else:
        print('maincode: NOT running after a reboot -> check would alert')


def forget():
    for name in ('camera', 'maincode'):
        if os.path.exists(_flagPath(name)):
            os.remove(_flagPath(name))
            print('cleared %s flag' % name)
    log('forget: flags cleared by hand')


COMMANDS = {'check': check, 'panel': panel, 'hourly': hourly, 'daily': daily,
            'status': status, 'forget': forget, 'install': installCrons}

if __name__ == '__main__':
    if len(sys.argv) != 2 or sys.argv[1] not in COMMANDS:
        print('usage: python3 boxHealth.py {%s}' % '|'.join(sorted(COMMANDS)))
        sys.exit(2)
    try:
        COMMANDS[sys.argv[1]]()
    except Exception as e:
        log('%s FAILED: %s: %s' % (sys.argv[1], e.__class__.__name__, e))
        raise
