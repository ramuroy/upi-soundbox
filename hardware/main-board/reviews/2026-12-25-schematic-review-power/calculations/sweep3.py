from hotplug import run
Ls=(.2e-6,.3e-6,.5e-6,1e-6,2e-6,3e-6,4e-6)
print('L uH',[l*1e6 for l in Ls],' peak V / rise / fall V/us')
for Vs in (21.0,):
 for Rd in (1.1,1.35,1.5,1.65):
  for tol in (0.95,1.05):
   for C11,C1 in ((0.085e-6,2.6e-6),(0.11e-6,2.6e-6),(0.11e-6,5.2e-6),(0.085e-6,2.0e-6)):
    rr=[run(Vs,L,0.03,C1,C11,Rd*tol,dt=1e-9) for L in Ls]
    print(f'Rd {Rd}x{tol} C11 {C11*1e6:.3f} C1 {C1*1e6:.1f}: ',' '.join(f'{r[0]:.1f}/{r[4]:.0f}/{r[5]:.0f}' for r in rr))
