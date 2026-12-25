import math
R1,R2=43.2e3,11.5e3
def trip(S,Vend,C,vth=1.228,V0=5.25,tol=1.007,td=1.2e-6):
    k=1+R1/R2*tol; Rp=R1*R2/(R1+R2); tau=Rp*C
    p=V0/k; t=0; dt=min(2e-9*max(1,C/1e-9),0.2e-6)
    v=V0
    while True:
        v=min(V0+S*t,Vend); p+=dt*(v/k-p)/tau; t+=dt
        if p>=vth: break
        if t>0.05: return None
    t+=td
    return min(V0+S*t,Vend),t*1e6
print('5V0 at the moment the lockout has acted (V), and delay from start of ramp (us)')
for C in (11e-9,4.7e-9*1.1,2.2e-9*1.1,1.1e-9,0.05e-9):
  for Vend in (6.5,9.45,21.0):
    row=[]
    for S in (0.5e3,1.2e3,3e3,6e3,30e3,1e6,30e6):
        r=trip(S,Vend,C); row.append('  none ' if r is None else f'{r[0]:5.2f}/{r[1]:5.0f}')
    print(f'C13 {C*1e9:5.2f} nF  Vend {Vend:5.2f}  S V/ms 0.5,1.2,3,6,30,1000,30000: ',' '.join(row))
tau=43.2e3*11.5e3/54.7e3*10e-9
print('tau us',tau*1e6)
# max ramp for 6.0 V: 5.878+S*(tau+1.2us)=6
for C in (9e-9,10e-9,11e-9,5.17e-9,2.42e-9,1.1e-9,0.05e-9): print(C, 'max S V/ms', (6-5.878)/((9.08e3*C+1.2e-6)*1e3))
# hot plug pin peak vs C13 at 5.5 V and 5.25 V and 5.0
from hotplug import run
for Vs in (5.0,5.25,5.5):
  for C in (10e-9*0.9*0.85,10e-9,4.7e-9*.9*.85,2.2e-9*.9*.85,1e-9*.9*.85,20e-12):
    m=0
    for L in (0.3e-6,1e-6,2e-6,3e-6):
      for C1 in (2.5e-6,4.7e-6):
        pass
    # long run needed to see settle: use analytic: max of filtered pin
    m=max(run(Vs,L,0.05,C1,0.1e-6,1.1,C13=C,T=400e-6 if C>4e-9 else 120e-6,dt=2e-9)[3] for L in (1e-6,2e-6,3e-6) for C1 in (2.5e-6,4.7e-6))
    print(f'Vs {Vs} C13 {C*1e9:.2f} nF pin peak nominal divider {m:.3f}; low-R tol x1.0055 {m*1.0055:.3f} against 1.183; static {Vs/4.7565:.3f}')
