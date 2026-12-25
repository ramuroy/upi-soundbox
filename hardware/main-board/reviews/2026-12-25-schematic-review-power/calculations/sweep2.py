from hotplug import run
Ls=(.1e-6,.2e-6,.3e-6,.5e-6,1e-6,2e-6,3e-6,4e-6,5e-6)
print('IN peak V / rise / fall V/us / peak W in each of two resistors. Vs 21.0, cable 30 mohm. L uH',[round(l*1e6,1) for l in Ls])
for C11 in (0.085e-6,0.11e-6,1e-6):
 for C1 in (2.0e-6,2.6e-6,5.2e-6):
  for Rd in (1.1,1.65,2.2,2.35,3.0):
    rr=[run(21.0,L,0.03,C1,C11,Rd,dt=1e-9) for L in Ls]
    print(f'C11 {C11*1e6:.3f} C1 {C1*1e6:.1f} Rd {Rd}: ',' '.join(f'{r[0]:.1f}/{r[4]:.0f}/{r[5]:.0f}/{r[6]**2*Rd/2:.0f}' for r in rr))
