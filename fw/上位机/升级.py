import os
import time
import struct
import threading
import tkinter as tk
from tkinter import ttk, filedialog, messagebox
import serial
import serial.tools.list_ports

# ==================== 协议常量 ====================
FRAME_HEAD = b"\xAA\x55"
FRAME_TAIL = b"\x0D\x0A"
DEV_ADDR = 0x01
PACKET_SIZE = 256
APP_MAX_SIZE = 48 * 1024  # 48KB
BAUDRATE = 115200

CMD_ERASE = 0x01
CMD_WRITE = 0x02
CMD_FINISH = 0x03


def calc_crc16(data: bytes) -> int:
    """CRC16-Modbus，与 STM32 端完全一致"""
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            if crc & 0x0001:
                crc = (crc >> 1) ^ 0xA001
            else:
                crc >>= 1
    return crc


def build_frame(cmd: int, payload: bytes = b"") -> bytes:
    """按自定义协议打包一帧"""
    body = struct.pack("<BBH", DEV_ADDR, cmd, len(payload)) + payload
    crc = calc_crc16(body)
    return FRAME_HEAD + body + struct.pack("<H", crc) + FRAME_TAIL


def read_ack(ser: serial.Serial, expected_cmd: int, timeout: float = 1.5):
    """
    从串口同步读取 11 字节应答帧：
    AA 55 | Addr | (Cmd|0x80) | 01 00 | Status | CRC_L CRC_H | 0D 0A
    返回 status (0x00/0x01/0x02)，超时返回 None
    """
    deadline = time.monotonic() + timeout
    buf = bytearray()

    while time.monotonic() < deadline:
        ser.timeout = max(0.02, min(0.1, deadline - time.monotonic()))
        chunk = ser.read(ser.in_waiting or 1)
        if not chunk:
            continue
        buf.extend(chunk)

        # 在缓存中寻找帧头 AA 55
        while len(buf) >= 11:
            head_idx = buf.find(FRAME_HEAD)
            if head_idx == -1:
                # 没找到帧头，保留最后一个字节防止刚好卡在 AA
                del buf[:-1]
                break
            if head_idx > 0:
                del buf[:head_idx]
            if len(buf) < 11:
                break

            frame = bytes(buf[:11])
            del buf[:11]

            # 校验帧尾、地址、应答功能码、长度、CRC16
            if frame[9:11] != FRAME_TAIL:
                continue
            addr, cmd, length = struct.unpack("<BBH", frame[2:6])
            if addr != DEV_ADDR or cmd != (expected_cmd | 0x80) or length != 1:
                continue
            recv_crc = struct.unpack("<H", frame[7:9])[0]
            if calc_crc16(frame[2:7]) != recv_crc:
                continue

            return frame[6]  # 返回状态码

    return None


class IAPUploaderApp:
    def __init__(self, root: tk.Tk):
        self.root = root
        self.root.title("STM32F103 串口 IAP 升级工具")
        self.root.geometry("560x420")
        self.root.resizable(False, False)

        self.is_running = False
        self.stop_event = threading.Event()
        self.bin_path = tk.StringVar()
        self.port_var = tk.StringVar()

        self._build_ui()
        self.refresh_ports()

    def _build_ui(self):
        pad = {"padx": 10, "pady": 6}

        # 1. 串口选择区
        frm_port = ttk.Frame(self.root)
        frm_port.pack(fill="x", **pad)
        ttk.Label(frm_port, text="串口号：").pack(side="left")
        self.cmb_port = ttk.Combobox(frm_port, textvariable=self.port_var, width=28, state="readonly")
        self.cmb_port.pack(side="left", padx=5)
        ttk.Button(frm_port, text="刷新串口", command=self.refresh_ports).pack(side="left", padx=5)
        ttk.Label(frm_port, text=f"波特率: {BAUDRATE}").pack(side="right")

        # 2. 固件选择区
        frm_file = ttk.Frame(self.root)
        frm_file.pack(fill="x", **pad)
        ttk.Label(frm_file, text="固件(.bin)：").pack(side="left")
        ttk.Entry(frm_file, textvariable=self.bin_path, width=42).pack(side="left", padx=5)
        ttk.Button(frm_file, text="选择文件", command=self.select_file).pack(side="left")

        # 3. 进度条与操作按钮
        frm_ctrl = ttk.Frame(self.root)
        frm_ctrl.pack(fill="x", **pad)
        self.progress = ttk.Progressbar(frm_ctrl, orient="horizontal", mode="determinate")
        self.progress.pack(side="left", fill="x", expand=True, padx=(0, 10))
        self.lbl_pct = ttk.Label(frm_ctrl, text="0%", width=5)
        self.lbl_pct.pack(side="left", padx=(0, 10))

        self.btn_start = ttk.Button(frm_ctrl, text="开始升级", command=self.toggle_upgrade)
        self.btn_start.pack(side="right")

        # 4. 日志窗口
        frm_log = ttk.Frame(self.root)
        frm_log.pack(fill="both", expand=True, **pad)
        self.txt_log = tk.Text(frm_log, height=15, state="disabled", font=("Consolas", 9))
        scroll = ttk.Scrollbar(frm_log, command=self.txt_log.yview)
        self.txt_log.configure(yscrollcommand=scroll.set)
        self.txt_log.pack(side="left", fill="both", expand=True)
        scroll.pack(side="right", fill="y")

    def log(self, msg: str):
        ts = time.strftime("%H:%M:%S")
        def _append():
            self.txt_log.configure(state="normal")
            self.txt_log.insert("end", f"[{ts}] {msg}\n")
            self.txt_log.see("end")
            self.txt_log.configure(state="disabled")
        self.root.after(0, _append)

    def set_progress(self, value: float):
        def _upd():
            self.progress["value"] = value
            self.lbl_pct.config(text=f"{int(value)}%")
        self.root.after(0, _upd)

    def refresh_ports(self):
        ports = [f"{p.device} - {p.description}" for p in serial.tools.list_ports.comports()]
        self.cmb_port["values"] = ports
        if ports:
            self.cmb_port.current(0)
        else:
            self.port_var.set("")

    def select_file(self):
        path = filedialog.askopenfilename(
            title="选择 App 固件 (.bin)",
            filetypes=[("Binary Files", "*.bin"), ("All Files", "*.*")]
        )
        if path:
            self.bin_path.set(path)

    def toggle_upgrade(self):
        if self.is_running:
            self.stop_event.set()
            self.log("正在中止升级...")
            return

        port_str = self.port_var.get()
        file_path = self.bin_path.get().strip()

        if not port_str:
            messagebox.showwarning("提示", "请先选择串口！")
            return
        if not os.path.isfile(file_path):
            messagebox.showwarning("提示", "请选择有效的 .bin 固件文件！")
            return

        fw_size = os.path.getsize(file_path)
        if fw_size == 0 or fw_size > APP_MAX_SIZE:
            messagebox.showerror("错误", f"固件大小异常（{fw_size} 字节），必须在 1 ~ {APP_MAX_SIZE} 字节之间！")
            return

        port_name = port_str.split(" - ")[0]
        self.is_running = True
        self.stop_event.clear()
        self.btn_start.config(text="中止")
        self.set_progress(0)

        threading.Thread(
            target=self._upgrade_worker,
            args=(port_name, file_path),
            daemon=True
        ).start()

    def _finish_ui(self):
        self.is_running = False
        self.root.after(0, lambda: self.btn_start.config(text="开始升级"))

    def _upgrade_worker(self, port_name: str, file_path: str):
        ser = None
        try:
            with open(file_path, "rb") as f:
                fw_bytes = f.read()

            fw_size = len(fw_bytes)
            total_pkgs = (fw_size + PACKET_SIZE - 1) // PACKET_SIZE
            self.log(f"加载固件: {os.path.basename(file_path)} ({fw_size} 字节, 共 {total_pkgs} 包)")

            ser = serial.Serial(port_name, BAUDRATE, timeout=0.1)
            ser.reset_input_buffer()

            # ========== 阶段一：循环握手并擦除 Flash (0x01) ==========
            self.log("等待设备握手... 请按下开发板【复位键】或重新上电（最多等待 20 秒）")
            erase_frame = build_frame(CMD_ERASE, struct.pack("<I", fw_size))
            handshaked = False

            for attempt in range(25):  # 25 * 0.8s = 20 秒等待窗口
                if self.stop_event.is_set():
                    self.log("升级已手动中止。")
                    return
                ser.reset_input_buffer()
                ser.write(erase_frame)
                status = read_ack(ser, CMD_ERASE, timeout=0.8)
                if status == 0x00:
                    handshaked = True
                    self.log("握手成功，App 区 Flash 擦除完成！")
                    break
                elif status == 0x02:
                    self.log("错误：单片机报告固件超限或 Flash 擦除失败 (0x02)。")
                    return

            if not handshaked:
                self.log("握手超时：未检测到 Bootloader 应答，请检查串口线或复位操作。")
                return

            # ========== 阶段二：分包发送固件数据 (0x02) ==========
            for idx in range(total_pkgs):
                if self.stop_event.is_set():
                    self.log("升级已手动中止。")
                    return

                chunk = fw_bytes[idx * PACKET_SIZE : (idx + 1) * PACKET_SIZE]
                payload = struct.pack("<H", idx) + chunk
                frame = build_frame(CMD_WRITE, payload)

                pkg_ok = False
                for retry in range(3):
                    ser.reset_input_buffer()
                    ser.write(frame)
                    status = read_ack(ser, CMD_WRITE, timeout=1.5)
                    if status == 0x00:
                        pkg_ok = True
                        break
                    elif status == 0x01:
                        self.log(f"第 {idx} 包 CRC 错，正在第 {retry + 1} 次重发...")
                    elif status == 0x02:
                        self.log(f"错误：第 {idx} 包写入失败或地址越界 (0x02)！")
                        return
                    else:
                        self.log(f"第 {idx} 包应答超时，正在第 {retry + 1} 次重发...")

                if not pkg_ok:
                    self.log(f"错误：第 {idx} 包连续 3 次发送失败，升级中止。")
                    return

                self.set_progress((idx + 1) / total_pkgs * 100.0)

            self.log("全部数据包写入完成，发送跳转指令 (0x03)...")

            # ========== 阶段三：升级完成并跳转 App (0x03) ==========
            finish_frame = build_frame(CMD_FINISH)
            ser.reset_input_buffer()
            ser.write(finish_frame)
            status = read_ack(ser, CMD_FINISH, timeout=1.5)
            if status == 0x00:
                self.log("升级成功！设备已跳转至 App 运行。")
            else:
                self.log("警告：未收到跳转应答（设备可能已直接复位跳转，请观察板子状态）。")

        except serial.SerialException as e:
            self.log(f"串口打开/通信异常：{e}")
        except Exception as e:
            self.log(f"未知异常：{e}")
        finally:
            if ser and ser.is_open:
                ser.close()
            self._finish_ui()


if __name__ == "__main__":
    root = tk.Tk()
    app = IAPUploaderApp(root)
    root.mainloop()