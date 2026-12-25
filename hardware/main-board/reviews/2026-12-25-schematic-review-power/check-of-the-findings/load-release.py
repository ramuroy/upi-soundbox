# 1 A load step on the joined VBUS/5V0 node (eFuse on, 18 mohm ignored): L,rc -> node(C11+Cout) || (Rd + C1)
kov=1.1627/5.5
def rel(vs,L,rc,c1,rd,cout,c13,i0=1.0,dt=2e-9,T=150e-6):
    c=0.085e-6+cout; rp=43.2e3*11.5e3/54.7e3
    i=i0; vi=vs-rc*i0; vc=vi; po=vi*kov; pk=vi; pp=po
    for _ in range(int(T/dt)):
        ir=(vi-vc)/rd
        i+=dt*(vs-vi-rc*i)/L; vi+=dt*(i-ir)/c; vc+=dt*ir/c1; po+=dt*(vi*kov-po)/(rp*c13)
        pk=max(pk,vi); pp=max(pp,po)
    return pk,max(pp,vs*kov)
for label,couts in (('with C2+C5 on the node (9.4 uF guaranteed, 6 uF pessimistic, 22 uF)',(6e-6,9.4e-6,22e-6)),('reviewer case: no 5V0 capacitance',(0.0,))):
    print(label)
    for src in (5.25,5.5):
        for c13 in (2.2e-9,3.3e-9,4.7e-9,10e-9):
            for rd in (1.1,1.35):
                w=max((rel(src,L,rc,c1,rd,co,c13*.75)[::-1]+(L,rc,co) for L in (0.3e-6,1e-6,2e-6,4e-6) for rc in (0.03,0.25) for c1 in (3.45e-6,5.25e-6) for co in couts))
                print(f'  source {src} V C13 {c13*1e9:4.1f} nF Rd {rd}: pin {w[0]:.4f} V (trip 1.183 min) VBUS {w[1]:.2f} V at L {w[2]*1e6:.1f} uH rc {w[3]} Cout {w[4]*1e6:.1f} uF')
