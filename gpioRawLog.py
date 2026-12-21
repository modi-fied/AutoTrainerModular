"""Raw camera-trigger GPIO log: every edge the Pi sees, BEFORE debouncing.

Why: the camera scripts keep an edge only if the pin still has the same value
50 ms later, so any noise pulse shorter than that is invisible in .events
(it only shows up as a repeated state, e.g. 0 then 0). This file records every
edge so the length and timing of the noise can be measured.

File: <Subject>_gpio_<YYYYMMDD>_<Master|Slave>.gpio in the day's video folder
(/home/pi/Desktop/Video/<YYYYMMDD>/). convertAndTransfer.py moves it to
<Subject>/gpio/ on the NAS ('gpio' must be listed in userInfo.in File_Exts).

Lines:
    <time>,<level>     time = same clock as the .events wall-time column
                       (s, 6 decimals); level = 1 high / 0 low after the edge
    #over,<second>,<n> more than MAX_PER_SEC edges in that second; only the
                       first MAX_PER_SEC were written, n were skipped
    #start,<time>      camera script started (gaps before it = not recording)

Pi4 (gpiod): time is the kernel's edge timestamp and level is the edge type,
so pulses down to tens of microseconds are measured correctly.
Pi3 (RPi.GPIO): time is taken in the interrupt callback and level is read
there, so pulses shorter than the callback delay (~0.1-1 ms) can be mis-read.

Must stay Python 3.5 compatible (Pi3 Master runs 3.5.3).
"""

import os
import threading
import datetime
import logging

MAX_PER_SEC = 20   # Pd hit 200/s all day (340 MB/day) -- #over lines keep the true rate


class RawEdgeLog(object):

    def __init__(self, dirFn, subject, cameraType):
        """dirFn() -> today's video folder (or None if not ready yet)."""
        self._dirFn = dirFn
        self._prefix = '%s_gpio_' % subject
        self._suffix = '_%s.gpio' % cameraType.capitalize()
        self._lock = threading.Lock()
        self._fh = None
        self._day = None
        self._sec = None
        self._n = 0
        self._errors = 0
        self._started = False

    def _open(self, t):
        day = datetime.datetime.now().strftime('%Y%m%d')
        if day == self._day and self._fh is not None:
            return self._fh
        if self._fh is not None:
            self._fh.close()
            self._fh = None
        d = self._dirFn()
        if not d:
            return None
        if not os.path.exists(d):
            os.makedirs(d)
        self._fh = open(os.path.join(d, self._prefix + day + self._suffix), 'a')
        self._day = day
        if not self._started:
            self._fh.write('#start,%.6f\n' % t)
            self._started = True
        return self._fh

    def write(self, t, level):
        """Record one edge. Never raises; gives up after repeated errors."""
        if self._errors > 20:
            return
        try:
            with self._lock:
                sec = int(t)
                if sec != self._sec:
                    if self._fh is not None:
                        if self._n > MAX_PER_SEC:
                            self._fh.write('#over,%d,%d\n' % (self._sec, self._n - MAX_PER_SEC))
                        self._fh.flush()
                    self._sec = sec
                    self._n = 0
                self._n += 1
                if self._n > MAX_PER_SEC:
                    return
                fh = self._open(t)
                if fh is not None:
                    fh.write('%.6f,%d\n' % (t, level))
        except Exception as e:
            self._errors += 1
            logging.debug('RawEdgeLog: write failed: %s' % e)

    def close(self):
        try:
            with self._lock:
                if self._fh is not None:
                    self._fh.close()
                    self._fh = None
        except Exception:
            pass
