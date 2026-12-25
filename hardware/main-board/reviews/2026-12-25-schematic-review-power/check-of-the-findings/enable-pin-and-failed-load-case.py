# VBUS node: source - rc - L - node(C11) - Rd - C1 ; node - RON - 5V0 node(Cout) - load ; both divider pins.
import itertools
R4,R5,R9,R10=499e3,200e3,43.2e3,11.5e3
def run(vs,L,rc,c1,c11,rd,ron,cout,c13,c17,i0,i1,on,dt=1e-9,T=80e-6,kov=1/4.7565*1.0,ken=0.30105,rs_hi=1.0):
    # steady start when on, else cold plug-in
    if on:
        i=i0; vi=vs-rc*i0; vc=vi; vo=vi-ron*i0
    else:
        i=vi=vc=vo=0.0
    po=vi*kov; pe=vi*ken
    rp=R9*R10/(R9+R10); re=R4*R5/(R4+R5)
    pk=vi; ppo=po; ppe=pe; t=0
    for _ in range(int(T/dt)):
        ir=(vi-vc)/rd
        io=(vi-vo)/ron if on else 0.0
        i+=dt*(vs-vi-rc*i)/L
        vi+=dt*(i-ir-io)/c11
        vc+=dt*ir/c1
        if on: vo+=dt*(io-i1)/cout
        po+=dt*(vi*kov-po)/(rp*c13); pe+=dt*(vi*ken-pe)/(re*c17)
        if vi>pk: pk=vi
        if po>ppo: ppo=po
        if pe>ppe: ppe=pe
    return pk,ppo,ppe
kmax=1/4.7565*1.0055   # highest OVLO divider ratio
kov=5.5/ (5.5/1.1627) and 1.1627/5.5
if __name__=='__main__':
    print('A. live 21 V plug-in, worst of L 0.3..4 uH, cable 30 mohm: VBUS peak, EN pin peak (end-of-life ratio 0.30105)')
    for rd in (1.1,1.35):
        for L in (1e-6,2e-6,3e-6,4e-6):
            for c1 in (2.0e-6,2.6e-6):
                a=run(21,L,0.03,c1,0.085e-6,rd,1,1,2.2e-9*.8,10e-12,0,0,False,T=40e-6)
                b=run(21,L,0.03,c1,0.085e-6,rd,1,1,2.2e-9*.8,8.5e-9,0,0,False,T=40e-6)
                print(f'  Rd {rd} L {L*1e6:.0f} uH C1 {c1*1e6:.1f} uF: VBUS {a[0]:5.2f} V  EN no cap {a[2]:.2f} V, 10 nF {b[2]:.2f} V')
    print('B. 1 A load release on 5V0 with its capacitors, 5.5 V source UNDER LOAD at the plug: OVLO pin peak (trip 1.183 min)')
    for c13 in (2.2e-9,3.3e-9,4.7e-9,10e-9):
        for rd in (1.1,1.35):
            w=0;wc=0
            for L in (0.3e-6,1e-6,2e-6,4e-6):
                for rc in (0.03,0.25):
                    vs=5.5
                    for cout in (6e-6,22e-6):
                        for ron in (0.012,0.03):
                            r=run(vs,L,rc,3.45e-6,0.085e-6,rd,ron,cout,c13*.8,8.5e-9,1.0,0.0,True,dt=2e-9,T=120e-6,kov=kov)
                            w=max(w,r[1])
                    r=run(vs,L,rc,3.45e-6,0.085e-6,rd,1e6,1.0,c13*.8,8.5e-9,0,0,False,dt=1e-9,T=80e-6,kov=kov); wc=max(wc,r[1])
            print(f'  C13 {c13*1e9:4.1f} nF Rd {rd}: load release {w:.4f} V, plug-in {wc:.4f} V; slope allowed {(6-5.878)/((9.08e3*c13*1.1+1.2e-6))/1e3:.2f} V/ms')
