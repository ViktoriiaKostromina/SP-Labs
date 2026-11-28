"""Paired Lab4 GPIO analysis: retain delayed/unmatched events without an800ms cap."""
import argparse,hashlib,json
from pathlib import Path
from lab3_vcd import capture,spans
from lab4_collect import summary
p=argparse.ArgumentParser();p.add_argument('workspace',type=Path);p.add_argument('scenario');p.add_argument('--output',type=Path);a=p.parse_args();w=a.workspace
path=w/'signals.vcd';edges,last=capture(path);r=json.loads((w/(a.scenario+'.result.json')).read_text())
gates=spans(edges,'REACTION');commits=r['commits']
sources={'pause_pin':[t for t,v in edges['PAUSE'][1:] if v==0],
         'close_pin':[t for t,v in edges['CLOSE'][1:] if v==0],
         'rfid':[t for t,v in edges['PRESENT_OR_RF_CS'] if v==1]}
original={k:list(v) for k,v in sources.items()};events=[];ambiguous=[]
# Same rule for both freshly measured implementations. A fixed3400ms window
# stays below the3500ms card/close spacing. Variable PAUSE timing can leave
# ambiguous associations; those are explicitly excluded rather than called fast.
if len(gates)==len(commits):
    for (start,stop),row in zip(gates,commits):
        src=row['src']
        if src not in sources:continue
        candidates=[t for t in sources[src] if 0<=start-t<3400000000]
        if len(candidates)!=1:
            ambiguous.append({'seq':int(row['seq']),'source':src,'candidate_n':len(candidates),'reaction_ns':start})
            continue
        edge=candidates[0];sources[src].remove(edge)
        events.append({'seq':int(row['seq']),'source':src,'edge_ns':edge,'reaction_ns':start,'durable_ns':stop,
                       'reaction_us':(start-edge)/1000,'durable_us':(stop-edge)/1000,
                       'commit_vcd_us':(stop-start)/1000,'commit_mcu_us':int(row['store_us'])})
adc=spans(edges,'ADC')
out={'source_sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'method':'unique preceding source edge within3400ms; same for both versions; ambiguous associations excluded and counted',
     'last_ns':last,'commit_gate_n':len(gates),'uart_commit_n':len(commits),'stimuli_n':{k:len(v) for k,v in original.items()},
     'unmatched_stimuli_n':{k:len(v) for k,v in sources.items()},'ambiguous_events':ambiguous,'events':events,
     'adc_pulse_us':summary([(b-a)/1000 for a,b in adc]),
     'adc_period_us':summary([(b-a)/1000 for (a,_),(b,_) in zip(adc,adc[1:])]),
     'commit_vcd_us':summary([(b-a)/1000 for a,b in gates]),
     'commit_disagreement_us':summary([x['commit_mcu_us']-x['commit_vcd_us'] for x in events])}
for kind,predicate in [('button',lambda x:x['source']!='rfid'),('rf',lambda x:x['source']=='rfid')]:
    for metric in ['reaction_us','durable_us']:out[kind+'_'+metric]=summary([x[metric] for x in events if predicate(x)])
(a.output or w/'vcd-lab4.result.json').write_text(json.dumps(out,indent=2));print(json.dumps({k:v for k,v in out.items() if k not in ['events','ambiguous_events']},indent=2))
