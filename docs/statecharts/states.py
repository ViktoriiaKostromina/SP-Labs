from pathlib import Path
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch
w=Path(__file__).resolve().parent
fig,axes=plt.subplots(2,2,figsize=(8.2,5.1))
def box(ax,x,y,s):
 ax.add_patch(FancyBboxPatch((x-.19,y-.062),.38,.124,boxstyle='round,pad=0.013',facecolor='#edf3f5',edgecolor='#3c5966',lw=1))
 ax.text(x,y,s,ha='center',va='center',fontsize=10)
def panel(ax,name,top,bottom,go,back,detail):
 ax.set_xlim(0,1);ax.set_ylim(0,1);ax.set_xticks([]);ax.set_yticks([])
 for sp in ax.spines.values():sp.set_color('#bac4c8')
 ax.text(.04,.92,name,weight='bold',fontsize=11)
 box(ax,.5,.73,top)
 if bottom:
  box(ax,.5,.29,bottom)
  for x,ya,yb in [(.36,.65,.37),(.64,.37,.65)]:
   ax.annotate('',(x,yb),(x,ya),arrowprops={'arrowstyle':'-|>','color':'#336174','lw':1.1})
  ax.text(.325,.50,go,ha='right',va='center',fontsize=7.8)
  ax.text(.68,.50,back,ha='left',va='center',fontsize=7.8)
 if detail:ax.text(.5,.105 if bottom else .42,detail,ha='center',va='center',fontsize=8,linespacing=1.35)
panel(axes[0,0],'Shift · root','available','writing','CARD / KEY /\nCOMMAND,\nзапис дозволено','STORED,\nзбігається\nномер запиту','У writing наступні зміни відкладаються.')
panel(axes[0,1],'SpiLedger · online','idle','serving','STEP,\nє запит','STEP,\nоперацію\nзавершено','У serving STEP продовжує обмін SPI.')
panel(axes[1,0],'Console · connected','quiet','sending','PRINT або\nRECORD_TX','DRAIN,\nчерга рядків\nпорожня','DRAIN звільняє переданий рядок.')
panel(axes[1,1],'Panel','sampling',None,'','','SAMPLE кожні 5 мс: кнопки.\nКожні 10 мс: результат ADC.\nСтан зберігається після вибірки.')
fig.subplots_adjust(hspace=.10,wspace=.06,left=.015,right=.985,top=.99,bottom=.02)
fig.savefig(w/'states5.png',dpi=180,bbox_inches='tight',pad_inches=.03)
