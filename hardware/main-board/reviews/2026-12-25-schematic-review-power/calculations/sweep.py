from hotplug import run
print('IN peak at Vs 21.0 V, cable R 30 mohm, C11 0.085 uF; columns L 0.5 1 2 3 4 5 uH')
for C1 in (2.0e-6,2.5e-6,3.3e-6,4.7e-6):
  for Rd in (0.7,1.1,1.6,2.2):
    print(f'C1 {C1*1e6:.1f} Rd {Rd}', ' '.join(f'{run(21.0,L,0.03,C1,0.085e-6,Rd,dt=1e-9)[0]:.2f}' for L in (.5e-6,1e-6,2e-6,3e-6,4e-6,5e-6)))
print('EN pin peak, ratio at resistor end of life (499k*0.964, 200k*1.036), and new 1.6 %, pin capacitance 10 pF / 20 pF, then with 10 nF on EN')
for tol in (0,0.016,0.036):
  for Cen in (10e-12,20e-12):
    print(tol,Cen,' '.join(f'{run(21.0,L,0.03,2.6e-6,0.085e-6,1.1,Ren1=499e3*(1-tol),Ren2=200e3*(1+tol),Cen=Cen,dt=1e-9)[1]:.2f}' for L in (.3e-6,1e-6,2e-6,3e-6)))
  r=200e3*(1+tol)/(200e3*(1+tol)+499e3*(1-tol))
  print('  static at 21 V',round(21*r,3),' VBUS at which EN reaches 6.5 V',round(6.5/r,2))
print('Vs 20.0 nominal ratio', ' '.join(f'{run(20.0,L,0.05,2.6e-6,0.085e-6,1.1,dt=1e-9)[1]:.2f}' for L in (.3e-6,1e-6,2e-6,3e-6)))
