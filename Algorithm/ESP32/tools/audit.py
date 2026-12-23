"""Run on the ESP32-C3 application and second-stage bootloader after linking."""
from pathlib import Path
import re
import subprocess
import sys

def require(ok, message):
    if not ok:
        raise SystemExit("PCB3 radio audit failed: " + message)

objdump, config, *images = sys.argv[1:]
active = set(Path(config).read_text(encoding="utf-8").splitlines())
for name in ("BT_ENABLED", "PM_ENABLE", "FREERTOS_USE_TICKLESS_IDLE", "BT_CTRL_MODEM_SLEEP",
             "SECURE_BOOT", "SECURE_FLASH_ENC_ENABLED", "SECURE_DISABLE_ROM_DL_MODE"):
    require("CONFIG_" + name + "=y" not in active, name)
require("CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y" in active, "USB console")
root = Path(__file__).resolve().parents[1]
source = (root / "main/main.cpp").read_text(encoding="utf-8")
require("uart_set_pin(port,21,20," in source and "WIFI_PS_NONE" in source, "UART or Wi-Fi")
require(not re.search(r"esp_efuse_\w*(?:write|burn)|esp_(?:light|deep)_sleep", source), "eFuse or sleep")
for image in images:
    text = subprocess.check_output([objdump, "-d", image], text=True, encoding="utf-8", errors="replace")
    require("riscv" in text and not re.search(r"\bwfi\b", text, re.I), image)
    print("PASS ESP32-C3: no WFI in", image)

