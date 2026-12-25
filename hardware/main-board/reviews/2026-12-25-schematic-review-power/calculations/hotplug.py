import math
# own time-domain solution: ideal step source Vs, series Lc,Rc -> node IN; C11 at IN; R (1.1) - C1; EN divider with pin C; OVLO divider with C13
def run(Vs,Lc,Rc,C1,C11,Rd,Ren1=499e3,Ren2=200e3,Cen=10e-12,Rov1=43.2e3,Rov2=11.5e3,C13=10e-9,T=60e-6,dt=2e-10,v0=0.0):
    i=0.0; v=v0; vc=v0; en=v0*Ren2/(Ren1+Ren2); ov=v0*Rov2/(Rov1+Rov2)
    pk=0;pken=0;pkov=0;sr=0;sf=0;ten=0;pkir=0;t=0
    n=int(T/dt)
    for k in range(n):
        # semi-implicit
        i+=dt*(Vs-Rc*i-v)/Lc
        ir=(v-vc)/Rd
        dv=(i-ir)/C11
        # implicit in v for ir
        vn=(v+dt/C11*(i+vc/Rd))/(1+dt/(C11*Rd))
        s=(vn-v)/dt
        v=vn
        vc+=dt*(v-vc)/Rd/C1
        en+=dt*((v-en)/Ren1-en/Ren2)/Cen
        ov+=dt*((v-ov)/Rov1-ov/Rov2)/C13
        pk=max(pk,v);pken=max(pken,en);pkov=max(pkov,ov);sr=max(sr,s);sf=min(sf,s);pkir=max(pkir,abs((v-vc)/Rd))
        if en>6.5: ten+=dt
    return pk,pken,ten*1e6,pkov,sr*1e-6,sf*1e-6,pkir
if __name__=='__main__':
    print('Vs  L(uH) R(mohm) C1eff Rd  | IN pk  EN pk(nom ratio) t>6.5us OVLOpk  dV/dt+ dV/dt-')
    for Vs in (5.25,5.5,9.45,12.6,15.75,21.0):
        for L in (0.1e-6,0.3e-6,1e-6,2e-6,3e-6):
            for C1 in (2.5e-6,4.7e-6):
                for Rd in (1.1,):
                    r=run(Vs,L,0.05,C1,0.1e-6,Rd)
                    print(f'{Vs:5.2f} {L*1e6:4.1f} 50 {C1*1e6:4.1f} {Rd:4.2f} | {r[0]:6.2f} {r[1]:6.2f} {r[2]:6.1f} {r[3]:6.3f} {r[4]:6.1f} {r[5]:6.1f}  IR {r[6]:.1f} A')
