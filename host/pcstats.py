"""Free memory and disk space, plus CPU, network and NVIDIA GPU readings for the monitor page. -1 means unknown."""
import ctypes
import os
import time

import psutil

SYSTEM_DRIVE = os.environ.get("SystemDrive", "C:") + "\\" if os.name == "nt" else "/"
MB = 1024 * 1024


class _Utilization(ctypes.Structure):
    _fields_ = [("gpu", ctypes.c_uint), ("memory", ctypes.c_uint)]


class Gpu:
    """NVML is loaded only while someone is looking, so a laptop GPU can go to sleep."""

    def __init__(self):
        self.nvml = self.handle = None

    def read(self):
        try:
            if not self.nvml:
                path = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "nvml.dll")
                nvml = ctypes.WinDLL(path)
                handle = ctypes.c_void_p()
                if nvml.nvmlInit_v2() or nvml.nvmlDeviceGetHandleByIndex_v2(0, ctypes.byref(handle)):
                    return -1, -1
                self.nvml, self.handle = nvml, handle
            use, temp = _Utilization(), ctypes.c_uint()
            if self.nvml.nvmlDeviceGetUtilizationRates(self.handle, ctypes.byref(use)) \
                    or self.nvml.nvmlDeviceGetTemperature(self.handle, 0, ctypes.byref(temp)):
                self.close()
                return -1, -1
            return use.gpu, temp.value
        except (OSError, AttributeError):
            return -1, -1

    def close(self):
        if self.nvml:
            self.nvml.nvmlShutdown()
        self.nvml = self.handle = None


def _net_bytes():
    nics = psutil.net_io_counters(pernic=True).items()
    real = [c for name, c in nics if "loopback" not in name.lower()]
    return sum(c.bytes_recv for c in real), sum(c.bytes_sent for c in real)


class Sampler:
    def __init__(self):
        self.gpu = Gpu()
        self.gpu_values, self.gpu_at = (-1, -1), 0.0
        self.net, self.at = _net_bytes(), time.monotonic()
        psutil.cpu_percent(None)

    def sample(self, watching):
        """(ram free MB, ram total MB, disk free MB, disk total MB, cpu %, gpu %, gpu °C, down B/s, up B/s)"""
        now, net = time.monotonic(), _net_bytes()
        span = max(now - self.at, 0.1)
        down, up = (max(0, int((new - old) / span)) for new, old in zip(net, self.net))
        self.net, self.at = net, now
        if not watching:
            self.gpu.close()
            self.gpu_values, self.gpu_at = (-1, -1), 0.0
        elif now - self.gpu_at >= 2:
            self.gpu_values, self.gpu_at = self.gpu.read(), now
        ram, disk = psutil.virtual_memory(), psutil.disk_usage(SYSTEM_DRIVE)
        return (ram.available // MB, ram.total // MB, disk.free // MB, disk.total // MB,
                round(psutil.cpu_percent(None)), *self.gpu_values, down, up)
