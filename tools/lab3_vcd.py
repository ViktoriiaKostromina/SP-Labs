"""Measure native VCD edges independently of firmware UART timestamps."""
import argparse
from bisect import bisect_right
import hashlib
import json
from pathlib import Path
from lab3_collect import summary


def capture(path):
    names, edges, levels = {}, {}, {}
    tick = 0
    with path.open() as src:
        for line in src:
            if line.startswith("$var "):
                _, _, width, symbol, name, *_ = line.split()
                if width == "1":
                    names[symbol] = name
                    edges[name] = []
            elif line.startswith("#"):
                tick = int(line[1:])
            elif line[0] in "01":
                symbol = line[1:].strip()
                if symbol in names:
                    value = int(line[0])
                    if levels.get(symbol) != value:
                        edges[names[symbol]].append((tick, value))
                    levels[symbol] = value
    return edges, tick


def spans(edges, name):
    return [(a,b) for (a,v),(b,w) in zip(edges[name],edges[name][1:]) if v==1 and w==0]


def main():
    p=argparse.ArgumentParser()
    p.add_argument("workspace",type=Path)
    p.add_argument("scenario")
    a=p.parse_args()
    w=a.workspace
    path=w/"signals.vcd"
    edges,end=capture(path)
    result=json.loads((w/(a.scenario+".result.json")).read_text())
    gates=spans(edges,"REACTION")
    commits=result["commits"]
    candidates={"pause_pin":[t for t,v in edges["PAUSE"][1:] if v==0],
                "close_pin":[t for t,v in edges["CLOSE"][1:] if v==0],
                "rfid":[t for t,v in edges["PRESENT_OR_RF_CS"] if v==1]}
    overlapping={src:sum(any(a<=t<b for a,b in gates) for t in vals)
                 for src,vals in candidates.items()}
    measurements=[]
    if len(commits)==len(gates):
        for (start,stop),row in zip(gates,commits):
            src=row["src"]
            if src not in candidates:
                continue
            possible=[t for t in candidates[src] if 0<=start-t<800000000]
            if not possible:
                continue
            edge=possible[-1]
            candidates[src].remove(edge)
            measurements.append(dict(seq=int(row["seq"]),source=src,edge_ns=edge,
                reaction_ns=start,durable_ns=stop,
                reaction_us=(start-edge)/1000, durable_us=(stop-edge)/1000,
                commit_vcd_us=(stop-start)/1000,commit_mcu_us=int(row["store_us"]),
                during_previous_commit=any(a<=edge<b for a,b in gates if a<start)))
    adc=spans(edges,"ADC")
    adc_ready=[b for _,b in adc]
    adc_age=[]
    for e in measurements:
        if e["source"]=="rfid":
            i=bisect_right(adc_ready,e["reaction_ns"])
            if i:adc_age.append((e["reaction_ns"]-adc_ready[i-1])/1000)
    d={
        "source_sha256":hashlib.sha256(path.read_bytes()).hexdigest(),"last_ns":end,
        "commit_gate_n":len(gates),"uart_commit_n":len(commits),
        "adc_pulse_us":summary([(b-a)/1000 for a,b in adc]),
        "adc_period_us":summary([(b-a)/1000 for (a,_),(b,_) in zip(adc,adc[1:])]),
        "unmatched_stimuli":{k:len(v) for k,v in candidates.items()},
        "overlap_buttons":sum(x["during_previous_commit"] and x["source"]!="rfid" for x in measurements),
        "overlap_stimuli":overlapping,
        "button_reaction_us":summary([x["reaction_us"] for x in measurements if x["source"]!="rfid"]),
        "button_durable_us":summary([x["durable_us"] for x in measurements if x["source"]!="rfid"]),
        "rf_reaction_us":summary([x["reaction_us"] for x in measurements if x["source"]=="rfid"]),
        "rf_durable_us":summary([x["durable_us"] for x in measurements if x["source"]=="rfid"]),
        "rf_adc_sample_age_us":summary(adc_age),
        "commit_vcd_us":summary([x["commit_vcd_us"] for x in measurements]),
        "commit_disagreement_us":summary([x["commit_mcu_us"]-x["commit_vcd_us"] for x in measurements]),
        "events":measurements,
    }
    (w/"vcd.result.json").write_text(json.dumps(d,indent=2))
    print(json.dumps({k:v for k,v in d.items() if k!="events"}))


if __name__=="__main__":
    main()
