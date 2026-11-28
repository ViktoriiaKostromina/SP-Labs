"""Draw an annotated native trace excerpt. This is a plot, not a screenshot."""
import argparse
import json
from pathlib import Path
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from lab3_vcd import capture

p=argparse.ArgumentParser()
p.add_argument("workspace",type=Path)
p.add_argument("output",type=Path)
a=p.parse_args()
d=json.loads((a.workspace/"vcd.result.json").read_text())
event=max((e for e in d["events"] if e["source"]=="pause_pin" and e["during_previous_commit"]),
          key=lambda e:e["reaction_us"])
edges,_=capture(a.workspace/"signals.vcd")
start=event["edge_ns"]-30000000
stop=event["durable_ns"]+25000000
fig,axs=plt.subplots(4,1,figsize=(10,5.5),sharex=True)
for ax,name,color in zip(axs,["PAUSE","REACTION","SD_CS","ADC"],["#345e87","#bd6219","#3b7654","#6e4b91"]):
    xy=edges[name]
    previous=next((v for t,v in reversed(xy) if t<=start),0)
    selected=[(start,previous)]+[(t,v) for t,v in xy if start<t<stop]
    selected.append((stop,selected[-1][1]))
    ax.step([(t-event["edge_ns"])/1e6 for t,v in selected],[v for t,v in selected],
            where="post",linewidth=1.35,color=color)
    ax.set_yticks([0,1])
    ax.set_ylabel(name,rotation=0,ha="right",va="center",labelpad=7,fontsize=9)
    ax.set_ylim(-.16,1.42)
    for x in (0,event["reaction_us"]/1000,event["durable_us"]/1000):
        ax.axvline(x,color="#4b5563",linestyle=":",linewidth=.9)
    ax.grid(axis="x",alpha=.18)
axs[0].annotate("",xy=(event["reaction_us"]/1000,1.2),xytext=(0,1.2),
                arrowprops={"arrowstyle":"<->","color":"#222222"})
axs[0].text(event["reaction_us"]/2000,1.25,
            f'фронт → реакція {event["reaction_us"]/1000:.3f} мс',
            ha="center",va="bottom",fontsize=9)
axs[-1].set_xlabel("Час від фронту PAUSE, мс")
fig.suptitle(f'ShiftToken S3 · native VCD · seq {event["seq"]}',fontsize=13)
fig.subplots_adjust(left=.15,right=.98,top=.86,bottom=.11,hspace=.13)
fig.savefig(a.output,dpi=175,facecolor="white")
plt.close(fig)
print(json.dumps(event))
