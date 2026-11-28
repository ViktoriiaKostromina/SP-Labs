"""Preserve one continuous native run; duration and continuity use MCU time."""
import argparse
import datetime
import hashlib
import json
import re
import socket
import statistics
import subprocess
import sys
import time
import zlib
from pathlib import Path


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def owned_listener(workspace, port):
    """Do not connect to another experiment if a port is claimed while queued."""
    own = int((workspace/'code.pid').read_text())
    cp = subprocess.run(['/usr/sbin/lsof','-t','-nP',f'-iTCP:{port}',
                         '-sTCP:LISTEN'],capture_output=True,text=True)
    pids = {int(x) for x in cp.stdout.split()}
    if not pids:
        return False
    parents = {}
    for line in subprocess.check_output(['ps','-axo','pid=,ppid='],text=True).splitlines():
        pid,parent = map(int,line.split());parents[pid]=parent
    for pid in pids:
        seen=set()
        while pid != own and pid in parents and pid not in seen:
            seen.add(pid);pid=parents[pid]
        if pid != own:
            raise RuntimeError('RFC2217 listener belongs to another app; no connection made')
    return True


def runtime_counter_error(tasks, state, first_ms):
    if not tasks or not state or first_ms is None:return None
    total=sum((int(x['runtime_hi'])<<32)+int(x['runtime_lo']) for x in tasks.values())
    quantum=1000000//int(state['tick_hz'])
    # The first heartbeat is an observed upper bound on startup time. OS ticks
    # are sampled after TASK rows; this bound needs no arbitrary CPU tolerance.
    upper=int(state['ticks'])*quantum+first_ms*1000+quantum+int(state.get('clk_max',0))
    return f'Impossible task runtime sum {total}us > clock upper bound {upper}us' if total>upper else None


def summary(values):
    if not values:
        return {"n": 0}
    x = sorted(values)
    return dict(n=len(x), min=x[0], avg=statistics.mean(x), max=x[-1], p99=x[(99*len(x)-1)//100])


def journal(path):
    image = path.read_bytes()
    rows = []
    for seq in range(1, 385):
        data = image[(127+seq)*512:(128+seq)*512]
        if data == bytes(512) or data == bytes([255])*512:
            break
        if (len(data) != 512 or data[:5] != b"STK1\x01"
                or int.from_bytes(data[9:13], "little") != seq
                or zlib.crc32(data[:36]) != int.from_bytes(data[36:40], "little")
                or data[40:] != bytes([255])*472):
            return rows, seq
        rows.append(dict(seq=seq, action=data[5], uid=data[13:13+data[6]].hex().upper(),
                         job=data[7], state=data[8], active_ms=int.from_bytes(data[20:28], "little"),
                         pause_ms=int.from_bytes(data[28:36], "little")))
    return rows, None


def main():
    p = argparse.ArgumentParser()
    p.add_argument("workspace", type=Path)
    p.add_argument("scenario", choices=["S1","S2","S2-rehearsal","S3","fault","recover","boundary","flood","export-only","commands"])
    p.add_argument("--ms", type=int, required=True)
    p.add_argument("--build-id", required=True)
    p.add_argument("--close", action="store_true")
    p.add_argument("--lab", choices=["3","4"], default="4")
    p.add_argument("--control-workspace",type=Path)
    p.add_argument("--capture-workspace",type=Path)
    p.add_argument("--after-recovery",action="store_true")
    p.add_argument("--inspect-on-failure",action="store_true")
    a = p.parse_args()
    if a.inspect_on_failure and a.scenario.startswith('S2'):
        raise SystemExit('Failure inspection hold is only for bounded short diagnostics')
    w = a.workspace.resolve()
    inputs = json.loads((w/"input.json").read_text())
    for name, digest in inputs["sha256"].items():
        if sha(w/name) != digest:
            raise SystemExit("Changed input: "+name)
    if a.scenario == "S2" and (a.ms != 3600000 or inputs["mode"] != 2):
        raise SystemExit("S2 requires 3,600,000 ms and nominal fixture mode")
    def save(name, data):
        f = w/name
        tmp = f.with_suffix(".tmp")
        tmp.write_text(json.dumps(data, indent=2))
        tmp.replace(f)
    def control(action):
        target=(a.control_workspace or w).resolve()
        cp = subprocess.run([sys.executable,"sim_command.py",target.name,action], cwd=target.parent,
                            capture_output=True,text=True,timeout=240)
        if cp.returncode:
            raise RuntimeError(action+": "+cp.stderr.strip())
    errors = []
    raw_path, tx_path = w/"uart.raw", w/"tx.jsonl"
    if raw_path.exists() or tx_path.exists():
        raise SystemExit("Use a fresh workspace; previous evidence exists")
    beats, boots, commits, acks, exports, faults, recovery = [], [], [], [], [], [], []
    stats, tx_counts = {}, {}
    os_tasks, os_state = {}, None
    mem = None
    wall_start = time.monotonic()
    started = datetime.datetime.now(datetime.timezone.utc).isoformat()
    first = None
    rate = 1000.
    last_data = wall_start
    sent_end = False
    burst_sent = False
    recovered_at=None
    export_requested=False
    record_count=0
    timed_cmds = [(7000,"pause"),(8500,"resume"),(10000,"close"),(11000,"status")]
    buf = b""
    try:
        with raw_path.open("xb", buffering=0) as raw, tx_path.open("x", buffering=1) as tx:
            while True:
                try:
                    if not owned_listener(w,inputs['port']):
                        raise ConnectionRefusedError('Owned listener not ready')
                    sock = socket.create_connection(("127.0.0.1", inputs["port"]), timeout=.3)
                    break
                except OSError:
                    if time.monotonic()-wall_start > 240:
                        raise RuntimeError("No owned simulator UART within 240 s")
                    time.sleep(.04)
            with sock:
                last_data=time.monotonic()
                sock.settimeout(.012)
                def send(cmd):
                    sock.sendall((cmd+"\n").encode())
                    tx_counts[cmd] = tx_counts.get(cmd, 0)+1
                    tx.write(json.dumps(dict(command=cmd, last_beat_ms=beats[-1]["t_ms"],
                                             wall_s=time.monotonic()-wall_start))+"\n")
                while True:
                    if time.monotonic()-last_data > 90:
                        raise RuntimeError("No UART progress for 90 s")
                    try:
                        block = sock.recv(65536)
                        if not block:
                            raise RuntimeError("UART disconnected; no reconnect allowed")
                        last_data=time.monotonic()
                        raw.write(block)
                        buf+=block
                    except socket.timeout:
                        pass
                    while b"\n" in buf:
                        line,buf=buf.split(b"\n",1)
                        line=line.decode("ascii","replace").rstrip("\r")
                        if 'FATAL reason=' in line:
                            raise RuntimeError('Firmware '+line[line.index('FATAL reason='):])
                        f=dict(re.findall(r"([a-z_]+)=([^ ]*)",line))
                        if line.startswith("BOOT "):
                            boots.append(f)
                            if len(boots)!=1 or f.get("lab")!=a.lab or f.get("build")!=a.build_id:
                                raise RuntimeError("Reset or wrong build banner")
                        elif line.startswith("BEAT "):
                            row={k:int(v) if v.isdigit() else v for k,v in f.items()}
                            if not boots:
                                raise RuntimeError("Missing startup banner")
                            now,current=time.monotonic(),row["t_ms"]
                            if beats:
                                gap=current-beats[-1]["t_ms"]
                                if row["n"]!=beats[-1]["n"]+1 or gap<=0:
                                    raise RuntimeError("Broken heartbeat continuity")
                                if a.scenario.startswith('S2') and gap>2500:
                                    raise RuntimeError('S2 heartbeat gap exceeds continuity bound2500ms')
                                dt=now-beat_wall
                                if dt>.15:
                                    rate=.75*rate+.25*gap/dt
                            else:
                                first=current
                                next_status=first+(10000 if a.scenario.startswith("S2") else 0)
                                next_export=first+37000
                            beat_wall=now
                            beats.append(row)
                            save("progress.json",dict(first_ms=first,last_ms=current,n=row["n"],
                                elapsed_ms=current-first,wall_s=now-wall_start,seq=row["seq"],
                                ratio=(current-first)/max((now-wall_start)*1000,1),rx_lost=row["rx_lost"]))
                        elif line.startswith("COMMIT "): commits.append(f)
                        elif line.startswith("ACK "): acks.append(f)
                        elif line.startswith("EXPORT "): exports.append(f)
                        elif line.startswith("STAT "): stats[f["name"]]=f
                        elif line.startswith("TASK "): os_tasks[f["name"]]=f
                        elif line.startswith("OS "): os_state=f
                        elif line.startswith("MEM "): mem=f
                        elif line.startswith("FAULT "): faults.append(f)
                        elif line.startswith("RECORD "): record_count+=1
                        elif line.startswith(("RECOVER ","TORN ","RECONCILED ")):
                            recovery.append(line)
                            if line.startswith('RECOVER '):recovered_at=int(f['t_ms'])
                    if first is None:
                        continue
                    current=beats[-1]["t_ms"]
                    elapsed=current-first
                    estimated=min(current+1500,current+(time.monotonic()-beat_wall)*rate)
                    if elapsed>=a.ms and not sent_end:
                        sent_end=True;end_wall=time.monotonic();stats_try=end_wall+.5
                    elif not sent_end:
                        if a.after_recovery and a.scenario in ['export-only','flood']:
                            if not export_requested and recovered_at is not None and estimated>=recovered_at+1000:
                                send('export');export_requested=True
                            if a.scenario=='flood' and export_requested and record_count and not burst_sent:
                                send('status\n'*512);burst_sent=True
                        elif a.scenario.startswith("S2") and current>=next_status:
                            send("status");next_status+=10000
                        elif a.scenario in ("S3","boundary"):
                            cmd_rate=20 if a.scenario=="S3" else (1,5,10,20,40,80)[min(5,int((estimated-first)//10000))]
                            if estimated>=next_status:
                                send("status");next_status=max(next_status+1000/cmd_rate,estimated-5)
                            if estimated>=next_export:
                                send("export");next_export+=6500
                        elif a.scenario=="flood" and not burst_sent and elapsed>=5000:
                            send("export")
                            send("status\n"*512)
                            burst_sent=True
                        elif a.scenario=="export-only" and not burst_sent and elapsed>=6000:
                            send("export");burst_sent=True
                        elif a.scenario=="commands" and timed_cmds and elapsed>=timed_cmds[0][0]:
                            _,cmd=timed_cmds.pop(0);send(cmd)
                    if sent_end and not mem and time.monotonic()>=stats_try:
                        send("\nstats")
                        stats_try=time.monotonic()+2
                    if sent_end and mem and elapsed>=a.ms+1000:
                        break
                    if sent_end and time.monotonic()-end_wall>30:
                        raise RuntimeError("No final stats after target")
    except (OSError,RuntimeError,ValueError,KeyError) as exc:
        errors.append(str(exc))
        if a.inspect_on_failure:
            save('failure-held.json',dict(error=str(exc),wall_s=time.monotonic()-wall_start,
                 held_utc=datetime.datetime.now(datetime.timezone.utc).isoformat()))
            deadline=time.monotonic()+120
            while time.monotonic()<deadline and not (w/'failure-release.json').exists():time.sleep(.1)
    finally:
        try:
            control("stop")
        except Exception as exc:
            errors.append(str(exc))
    # The stop command returns before the extension exports VCD and SD writeback.
    # Read only after export exists and both files have stopped changing.
    stop_deadline=time.monotonic()+25
    previous=None
    stable_since=None
    capture_root=(a.capture_workspace or w).resolve()
    if a.capture_workspace and (capture_root != (a.control_workspace or w).resolve() or capture_root not in w.parents):
        raise RuntimeError('Capture source must be the owned control parent')
    while time.monotonic()<stop_deadline:
        if (capture_root/"signals.vcd").is_file() and (capture_root/"journal.img").is_file() and not (capture_root/"journal.img.tmp").exists():
            stamp=tuple((p.stat().st_size,p.stat().st_mtime_ns) for p in (capture_root/"signals.vcd",capture_root/"journal.img"))
            if stamp!=previous:
                previous,stable_since=stamp,time.monotonic()
            elif time.monotonic()-stable_since>=2:
                break
        time.sleep(.25)
    if capture_root!=w:
        import shutil
        for name in ['signals.vcd','journal.img']:
            if (capture_root/name).exists():shutil.copy2(capture_root/name,w/name)
    if (w/"journal.img").is_file():
        rows,tail=journal(w/"journal.img")
        save("journal.result.json",dict(entries=rows,bad_tail=tail,image_sha256=sha(w/"journal.img")))
    else:
        rows,tail=[],None
        errors.append("SD writeback did not finish; preserve .tmp without claiming durable image")
    elapsed=beats[-1]["t_ms"]-first if beats else 0
    if elapsed<a.ms:errors.append("MCU duration below target")
    if len(stats)!=8 or mem is None:errors.append("Missing timing/memory telemetry")
    if len(boots)!=1:errors.append("Expected one identified boot")
    if a.lab=="4" and (len(os_tasks)!=4 or not os_state):errors.append("Missing per-task/OS telemetry")
    if a.lab=='4' and os_tasks and os_state:
        clock_error=runtime_counter_error(os_tasks,os_state,first)
        if clock_error:errors.append(clock_error)
    if os_state and int(os_state["q_lost"]) and a.scenario.startswith("S2"):
        errors.append("Product event queue overflow in nominal continuous run")
    if a.scenario.startswith("S2") and beats:
        if any(beats[-1][key] for key in ("rx_lost","drop","rf_fault","sd_fault")):
            errors.append("Nonzero fault/overflow counters in S2")
        expected=120 if a.scenario=="S2" else 4*(1+(a.ms-65000)//120000) if a.ms>=65000 else 0
        if len(rows)!=expected or len(commits)!=expected or tail is not None:
            errors.append(f"Expected {expected} transitions, SD={len(rows)}, UART={len(commits)}, tail={tail}")
        else:
            for i in range(0,expected,4):
                j=rows[i:i+4]
                c=commits[i:i+4]
                at=[int(x["accepted_ms"]) for x in c]
                if ([x["action"] for x in j]!=[1,2,3,4] or [x["state"] for x in j]!=[1,2,1,3]
                    or [int(x["seq"]) for x in c]!=list(range(i+1,i+5))
                    or [int(x["action"]) for x in c]!=[1,2,3,4] or len({(x["uid"],x["job"]) for x in j})!=1
                    or j[3]["active_ms"]!=at[1]-at[0]+at[3]-at[2] or j[3]["pause_ms"]!=at[2]-at[1]):
                    errors.append(f"Invalid session arithmetic at seq {i+1}")
            if beats[-1]["seq"]!=expected or beats[-1]["state"]!="CLOSED":
                errors.append("Unexpected S2 terminal state/sequence")
    for name,digest in inputs["sha256"].items():
        if name!="journal.img" and sha(w/name)!=digest:errors.append("Changed during run: "+name)
    if not (w/"signals.vcd").is_file():errors.append("VCD missing")
    if a.close:
        try:control("close")
        except Exception as exc:errors.append(str(exc))
    result=dict(scenario=a.scenario,target_ms=a.ms,elapsed_ms=elapsed,first_ms=first,
        after_recovery=a.after_recovery,recovered_at_ms=recovered_at,export_records=record_count,
        last_ms=beats[-1]["t_ms"] if beats else None, wall_s=time.monotonic()-wall_start,
        started_utc=started,finished_utc=datetime.datetime.now(datetime.timezone.utc).isoformat(),
        valid_capture=not errors,errors=errors,input=inputs,boot=boots,heartbeat_count=len(beats),
        heartbeat_gap_ms=summary([b["t_ms"]-a["t_ms"] for a,b in zip(beats,beats[1:])]),
        final_beat=beats[-1] if beats else None,records=len(rows),bad_tail=tail,commits=commits,
        stats=stats,mem=mem,os_tasks=os_tasks,os_state=os_state,tx_counts=tx_counts,rx_ack_n=len(acks),faults=faults,recovery=recovery,
        ack_us=summary([int(x["lf_to_ack_us"]) for x in acks if x.get("lf_to_ack_us","").isdigit()]),
        store_us=summary([int(x["store_us"]) for x in commits]),
        export_us=summary([int(x["elapsed_us"]) for x in exports if x.get("elapsed_us","").isdigit()]),
        cpu_busy_pct=summary([b["busy_pct"] for b in beats]),
        evidence_sha256={n:sha(w/n) for n in ("uart.raw","tx.jsonl","signals.vcd","journal.img","journal.result.json") if (w/n).exists()})
    save(a.scenario+".result.json",result)
    print(json.dumps({k:result[k] for k in ("scenario","valid_capture","elapsed_ms","records","errors")}))
    return bool(errors)


if __name__=="__main__":
    raise SystemExit(main())
