"""Prepare a private ShiftToken Wokwi run directory without changing the product diagram."""
import argparse,gzip,hashlib,json,secrets,shutil,socket
from pathlib import Path

p=argparse.ArgumentParser()
p.add_argument("name")
p.add_argument("--root",type=Path,required=True)
p.add_argument("--port",type=int,required=True)
p.add_argument("--mode",type=int,choices=(0,1,2,3,4),default=0)
p.add_argument("--image",type=Path)
p.add_argument("--firmware",type=Path,default=Path("firmware/build"))
p.add_argument("--trace",action="store_true")
p.add_argument("--bench",action="store_true")
p.add_argument("--quiet-uart",action="store_true")
p.add_argument("--tick-trace",action="store_true")
a=p.parse_args()
if not a.name.isalnum():raise SystemExit("Use an alphanumeric run name")
with socket.socket() as sock:sock.bind(("127.0.0.1",a.port))
out=a.root/("ShiftToken-Lab4-"+a.name)
out.mkdir(parents=True,exist_ok=False)
diagram=json.loads(Path("diagram.json").read_text())
diagram["parts"]=[part for part in diagram["parts"] if part["id"]!="logic"]
for part in diagram["parts"]:
 if part["id"]=="title":part["attrs"]["text"]="ShiftToken — FreeRTOS/session comparison"
diagram["connections"]=[c for c in diagram["connections"] if not any(x.startswith("logic:") for x in c[:2])]
if a.mode:
 devices={"rfid","rf_fault","pause","close","fault_label"}
 diagram["parts"]=[x for x in diagram["parts"] if x["id"] not in devices]
 diagram["connections"]=[c for c in diagram["connections"] if not any(x.split(":")[0] in devices for x in c[:2])]
 diagram["parts"].append(dict(type="chip-shift-fixture",id="fixture",top=10,left=390,attrs={"mode":str(a.mode)}))
 for pin,wire in (("SCK","PB3"),("MOSI","PB5"),("MISO","PB4"),("CS","PB0.1"),("PAUSE","PA1"),("CLOSE","PA6"),("COMMIT","PA9")):
  diagram["connections"].append([f"nucleo:{wire}",f"fixture:{pin}","blue",[]])
 for name in ("shift-fixture.chip.wasm","shift-fixture.chip.json"):
  shutil.copy2(Path("sim/lab3")/name,out/name)
probes=["nucleo:PA1","nucleo:PA6","nucleo:PA7","nucleo:PA9","nucleo:PA4",
        "nucleo:PA2","fixture:PRESENT" if a.mode else "nucleo:PB0.1","nucleo:PA8"]
if a.mode==2:
 probes[5]="nucleo:PA5"  # avoid recording every UART bit throughout S2
 probes[7]="nucleo:PA5"  # retain the full-hour capture instead of every foreground gate
if a.trace:
 probes[4]="nucleo:PA10";probes[7]="nucleo:PA11"
if a.bench:
 probes=["nucleo:PB6","nucleo:PB7","nucleo:PA12","nucleo:PA10","nucleo:PA11","nucleo:PA2","nucleo:PA7","nucleo:PA9"]
elif a.quiet_uart:
 probes[5]="nucleo:PA5"
if a.tick_trace and not a.bench:probes[5]="nucleo:PA12"
attrs={"bufferSize":"5000000","channelNames":"PAUSE,CLOSE,ADC,REACTION,SD_CS,UART_OR_LED,PRESENT_OR_RF_CS,GATE"}
if a.mode==2:attrs['channelNames']=attrs['channelNames'].replace('GATE','STATUS_LED')
if a.trace:attrs['channelNames']='PAUSE,CLOSE,ADC,REACTION,TASK0,UART_OR_LED,PRESENT_OR_RF_CS,TASK1'
if a.bench:attrs['channelNames']='NOTIFY,ISR,TICK,TASK0,TASK1,UART_TX,ADC,REACTION'
if a.tick_trace and not a.bench:attrs['channelNames']=attrs['channelNames'].replace('UART_OR_LED','TICK')
diagram["parts"].append(dict(type="wokwi-logic-analyzer",id="logic",top=35,left=640,attrs=attrs))
diagram["connections"]+= [[wire,f"logic:D{i}","gray",[]] for i,wire in enumerate(probes)]
(out/".vscode").mkdir()
(out/".vscode/settings.json").write_text(json.dumps({"wokwi.hidePersonalInfo":True}))
(out/"diagram.json").write_text(json.dumps(diagram,ensure_ascii=False,indent=2))
for ext in ("elf","hex","bin"):shutil.copy2(a.firmware/f"firmware.{ext}",out/f"firmware.{ext}")
image=(a.image.read_bytes() if a.image else gzip.decompress(Path("sim/sd-blank.img.gz").read_bytes()))
if len(image)!=8*1024*1024:raise SystemExit("Expected private 8 MiB SD image")
(out/"journal.img").write_bytes(image)
cfg=f"""[wokwi]
version = 1
firmware = 'firmware.hex'
elf = 'firmware.elf'
vcdFile = 'signals.vcd'
rfc2217ServerPort = {a.port}
[[sdcard]]
image = 'journal.img'
size = '8M'
writeback = true
"""
if a.mode:cfg+="\n[[chip]]\nname = 'shift-fixture'\nbinary = 'shift-fixture.chip.wasm'\n"
(out/"wokwi.toml").write_text(cfg)
(out/"shift-control.json").write_text(json.dumps({"token":secrets.token_hex(16)}))
manifest={"mode":a.mode,"trace":a.trace,"bench":a.bench,"quiet_uart":a.quiet_uart,"port":a.port,"probes":dict(enumerate(probes)),"sha256":{f.relative_to(out).as_posix():hashlib.sha256(f.read_bytes()).hexdigest() for f in out.rglob('*') if f.is_file() and f.name!="shift-control.json"}}
manifest['tick_trace']=a.tick_trace
(out/"input.json").write_text(json.dumps(manifest,indent=2))
print(out.resolve())
