from hotplug import run
print('21 V live plug, cable 30 mohm: IN peak / fall V/us / peak W in each of the two resistors / EN peak without C')
for R in (2.2,2.7,3.3):
  for L in (.2e-6,.3e-6,.5e-6,1e-6,2e-6,3e-6,4e-6):
    a=[]
    for C1 in (2.6e-6,2.0e-6):
      r=run(21.0,L,.03,C1,.1e-6,R/2,dt=1e-9)
      a.append(f'{r[0]:.1f}/{r[5]:.0f}/{(r[6]/2)**2*R:.0f}W/{r[1]:.2f}')
    print(R,round(L*1e6,1),a)
print('same with 150 mohm of cable and contacts')
for R in (2.2,2.7,3.3):
  print(R,[f"{run(21.0,L,.15,2.6e-6,.1e-6,R/2,dt=1e-9)[0]:.1f}" for L in (1e-6,2e-6,3e-6,4e-6)])
print('EN peak at 9.45/12.6/15.75 V, 3 uH, EoL ratio, no cap')
for V in (9.45,12.6,15.75): print(V,[round(x,2) for x in run(V,3e-6,.03,2.6e-6,.1e-6,1.1,Ren1=481e3,Ren2=207.2e3,dt=1e-9)[:2]])
