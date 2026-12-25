from hotplug import run
import math
k=1/1.0055
print('plug-in at a good charger: highest OVLO pin voltage incl. divider tolerance (trip 1.183 min)')
for C13n in (2.2e-9,10e-9):
  for Rd in (1.1,1.5):
    for Vs in (5.25,5.5):
      m=0;w=None
      for L in (.3e-6,1e-6,2e-6,3e-6,4e-6):
        for Rc in (.03,.25):
          for C1 in (3.45e-6,5.25e-6):
            r=run(Vs,L,Rc,C1,.1e-6,Rd,C13=C13n*.9*.85,T=(150e-6 if C13n<5e-9 else 400e-6),dt=2e-9)[3]/k
            if r>m: m=r;w=(L*1e6,Rc,C1*1e6)
      print(f'C13 {C13n*1e9} nF Rd {Rd} Vs {Vs}: {m:.4f} V, settled {Vs/4.7565*1.0055:.4f}, worst case {w}')
print('EN pin with 10 nF, 21 V live plug, EoL ratio: static',21*207.2/(207.2+481.04))
for L in (1e-6,3e-6):
    print(L, run(21.0,L,.03,2.6e-6,.085e-6,1.1,Ren1=481e3,Ren2=207.2e3,Cen=7.65e-9,T=60e-6,dt=2e-9)[1],'V in the first 60 us')
for Vs,ratio in ((4.75,.2861),(5.25,.2861),(21,.2861)):
    tau=499e3*200e3/699e3*10e-9
    e=Vs*ratio
    print(f'Vs {Vs}: EN tau {tau*1e3:.2f} ms, reaches 1.2 V after {-tau*math.log(1-1.2/e)*1e3:.2f} ms' if e>1.2 else 'never')
print('OVLO pin at 21 V reaches 1.228 V after us:',-9.083e3*2.2e-9*math.log(1-1.228/(21/4.7565))*1e6, -9.083e3*10e-9*math.log(1-1.228/(21/4.7565))*1e6)
# 5V0 at runaway, 2.2 nF +10 % and tOVLO 1.2us TYP
for C in (10e-9,2.2e-9): print('allowed source slope V/ms to stay under 6.0 V',C,(6-5.878)/((9.083e3*C*1.1+1.2e-6)*1e3))
# rail numbers
RG=.0035
def span(t,b,tol): return 1+t*(1-tol)/(b*(1+tol)),1+t*(1+tol)/(b*(1-tol))
a,b=span(43.2,10,RG); print('3V3',.6*.989*a-1e-7*43.2e3,.6*1.0075*b+1e-7*43.2e3, 'nominal',.6*5.32)
a,b=span(43.2,11.5,RG); print('OVLO trip',1.183*a-1e-7*43.2e3,1.228*b+1e-7*43.2e3,'release',1.076*a-.00432,1.12*b+.00432)
for tol in (.016,.036):
  a,b=span(499,200,tol); print('EN on',1.183*a-.0499,1.228*b+.0499,'off',1.076*a-.0499,1.12*b+.0499)
print('supervisor',2.93*.98,2.93*1.02,2.93*1.02*1.015)
print('ILIM EoL',1.55/1.036,1.905/.964, 'fast trip', 1.55*1.7,1.905*2.4)
print('blanking ms',1.286*10*.9*.85/2.72,1.741*11/1.5, 'ramp V/ms C12 10n',3.3/10*1.4/3.4/1.1,3.3/10*5.7/3.4/.765,' 2.2n',3.3/2.2*1.4/3.4/1.1,3.3/2.2*5.7/3.4/.765)
# ripple/coil/droop
L=2.2e-6; 
for Vin in (3.6,5.0,5.88): print('ripple',Vin,(Vin-3.24)*3.24/Vin/(2.5e6*.8*L))
Ls=2.64e-6;C=27.6e-6;dI=.36
print('droop est mV',1e3*(Ls*dI**2/(2*C*(4.4-3.2-.36*.35))+dI*.5e-6/C),'overshoot',1e3*(Ls*dI**2/(2*C*3.2)+dI*.5e-6/C))
# module power input
P33=(.5+.015+.0015+.0061)*3.239
for V in (4.5,5.0):
  print(V,'buck',P33/.85/V,'BL',4*(V-2.8)/(130*.964),'amp peak (5 V sine into 7.2 ohm, clip) ',(V/7.2)/.9)
print('sum 4.5 peak',P33/.85/4.5+4*1.7/(125.3)+4.5/7.2/.9)
print('sum 5.0 peak',P33/.85/5+4*2.2/(125.3)+5/7.2/.9, 'sum 5.5', P33/.85/5.5+4*2.7/125.3+5.5/7.2/.9)
# latch clear
C=(4.7+.1)*1e-6*1.1; R=1/(1/699e3+1/54.7e3)
print('VBUS 5.25->1.55 V after unplug ms',R*C*math.log(5.25/1.55)*1e3,'with 24 uF of 5V0 behind the body diode from 2.75 V',R*(C+24e-6)*math.log(2.75/1.55)*1e3)
print('LED mA',(3.135-2.5)/1.02/1.036,(3.239-1.7)/1.02/.964)
print('R101 W steady 0; R11/R12 at 21 V mW',21**2/54.7)
