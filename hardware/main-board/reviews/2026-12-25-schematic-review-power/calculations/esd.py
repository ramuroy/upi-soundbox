# running unit: VBUS steady, C13 charged; 15 kV (150 pF / 330 ohm) into VBUS, and a 1 A load release on 5V0. pin peak vs C13
def run(Vs,L,Rc,C1,C11,Rd,C13,Vesd=0,dI=0,I0=1.3,C5=9.4e-6,eon=True,T=300e-6,dt=1e-9,k=4.7565/1.0055):
    Rp=43.2e3*11.5e3/54.7e3
    v=Vs-I0*Rc; vc=v; i=I0; p=v/k; ve=Vesd; pk=v;pp=p
    C=C11+(C5 if eon else 0)   # eFuse on: 5V0 capacitors sit on VBUS through 10-18 mohm
    # keep separately: node v (C11) and v5 through Ron
    v5=v; Ron=0.018
    n=int(T/dt)
    for q in range(n):
        i+=dt*(Vs-Rc*i-v)/L
        ie=(ve-v)/330 if Vesd else 0
        if Vesd: ve-=dt*ie/150e-12
        load=I0-dI
        g=1/Rd+1/Ron
        v=(v+dt/C11*(i+ie+vc/Rd+v5/Ron))/(1+dt/C11*g)
        vc+=dt*(v-vc)/Rd/C1
        v5+=dt*((v-v5)/Ron-load)/C5
        p+=dt*(v/k-p)/(Rp*C13)
        pk=max(pk,v);pp=max(pp,p)
    return pk,pp
for Vs in (5.0,5.25,5.4,5.5):
  for C13 in (10e-9,4.7e-9,2.2e-9,1e-9,50e-12):
    e=[max(run(Vs,L,0.1,C1,0.1e-6,1.1,C13*0.9*0.85 if C13>1e-10 else C13,Vesd=vv,dI=0,I0=0.3,T=80e-6)[1] for L in (1e-6,2e-6) for C1 in (2.5e-6,4.7e-6)) for vv in (8e3,15e3)]
    d=max(run(Vs,L,0.1,2.5e-6,0.1e-6,1.1,C13*0.9*0.85 if C13>1e-10 else C13,dI=1.0,T=150e-6)[1] for L in (1e-6,2e-6,3e-6))
    print(f'Vs {Vs} C13 {C13*1e9:.2f}: pin peak  8 kV {e[0]:.3f}  15 kV {e[1]:.3f}  1 A load release {d:.3f}  (trip min 1.183)')
