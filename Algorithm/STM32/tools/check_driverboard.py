"""Read only the DriverBoard document from a JLCEDA Pro project. Do not inspect earlier designs."""
from pathlib import Path
import hashlib
import json
import sys
from zipfile import ZipFile

root = Path(__file__).resolve().parents[1]
path = Path(sys.argv[1]) if len(sys.argv)>1 else root.parents[1] / "Hardware_Design/新版PCB.epro2"
digest = hashlib.sha256(path.read_bytes()).hexdigest()
if not digest.startswith("84fb89885428fceb"):
    raise SystemExit("Changed hardware snapshot. Review the network and pin tables before accepting this revision.")
with ZipFile(path) as project:
    text = project.read(next(n for n in project.namelist() if n.endswith(".epru"))).decode("utf8")

pads, names = {}, {}
selected = False
for line in text.splitlines():
    if not line.startswith('{"type":') or "||{" not in line:
        continue
    key, raw = line.rstrip("|").split("||",1)
    if key.startswith('{"type":"DOCHEAD"'):
        if selected: break
        selected=json.loads(raw).get("uuid")=="58cd57ee8dd63363"
        continue
    if not selected: continue
    if key.startswith('{"type":"ATTR"'):
        attr=json.loads(raw)
        if attr["key"]=="Designator": names[attr["value"]]=attr["parentId"]
    if key.startswith('{"type":"PAD_NET"'):
        _,component,n,*_ = json.loads(json.loads(key)["id"])
        pads[component,n]=json.loads(raw)["padNet"]

def net(name,n):
    return pads[names[name],str(n)]

def check(expected,*endpoints):
    for component,pin in endpoints:
        actual=net(component,pin)
        if actual!=expected:
            raise SystemExit(f"{component}.{pin} expected {expected}, found {actual}")

check("PA12 STBY",("U7",71),("U3",19),("U4",19))
for position, label, bridge, ab, index, a, b, ua, ub in [
    ("左前","LF","U3",0,0,"PA15","PB3",77,89),
    ("右前","RF","U3",1,1,"PB4","PB5",90,91),
    ("左后","LB","U4",0,2,"PB6","PB7",92,93),
    ("右后","RB","U4",1,3,"PA0","PA1",23,24),
]:
    check(f"PA{8+index} TIM1_CH{index+1}",("U7",67+index),(bridge,15 if ab else 23))
    check(f"PD{index*2}",("U7",81+2*index),(bridge,17 if ab else 21))
    check(f"PD{index*2+1}",("U7",82+2*index),(bridge,16 if ab else 22))
    check(f"{a} TIM{index+2}_CH1",("U7",ua),(position,3))
    check(f"{b} TIM{index+2}_CH2",("U7",ub),(position,4))
    check(label+"_2",(position,1),(bridge,7 if ab else 5),(bridge,8 if ab else 6))
    check(label+"_1",(position,6),(bridge,11 if ab else 1),(bridge,12 if ab else 2))
    check("VCC+5V",(position,2))
    check("GND",(position,5))
for network, u7pin, unit, pin in [
    ("PA13",72,"H2",1),("PA14",76,"H2",2),("NRST",14,"H2",5),("BOOT0",94,"H17",2),
    ("PA2/USART2_TX/WIFI",25,"H13",7),("PA3/USART2_RX/WIFI",26,"H13",8),
    ("PD8 USART3_TX",55,"U2",3),("PD9 USART3_RX",56,"U2",2),
    ("PC10/UART4_TX/BT",78,"H11",2),("PC11/UART4_RX/BT",79,"H11",3),("BT_STATE",4,"H11",1),
    ("PA6",31,"LED1",4),("BUZZER",51,"R17",1),("OLED-BUTTON",80,"SW2",2),
    ("PB8/IIC_SCL",95,"H10",2),("PB9/IIC_SDA",96,"H10",1),
    ("PB8/IIC_SCL",95,"H9",3),("PB9/IIC_SDA",96,"H9",4),("PC1/IMU INT",16,"H9",8),
    ("PC6 TIM8_CH1",63,"H1",1),("PC7 TIM8_CH2",64,"H3",1),("PC8 TIM8_CH3",65,"H4",1),
]:
    check(network,("U7",u7pin),(unit,pin))
check("VCC+3.3V",("H18",1),("H2",4),("H17",1))
check("GND",("H18",2),("H2",3))
check("VCC+3.3V",("BUZZER1",1),("U2",16),("H9",1))
check("GND",("Q1",2),("LED1",3),("H9",2),("H9",7))
check("VCC+5V",("LED1",1))
check(net("Q1",1),("R17",2))
check(net("Q1",3),("BUZZER1",2))
check("USB_DP",("USBC-TTL","A6"),("U2",5))
check("USB_DM",("USBC-TTL","A7"),("U2",6))
if any(pads.get((names["U7"],str(n))) in {"VBUS","USB_DP","USB_DM"} for n in range(1,101)):
    raise SystemExit("Review host presence signalling on changed USB wiring")
print("PASS DriverBoard network snapshot",digest)
