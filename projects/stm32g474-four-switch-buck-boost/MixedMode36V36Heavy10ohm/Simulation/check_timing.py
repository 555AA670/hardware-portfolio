import numpy as np
P=18128; DT=328; A1=4532; S=512; F=2.72e9
x=np.linspace(.1,.18,80001,dtype=np.float32)
d1=np.minimum(np.float32(.88),np.float32(.73)+x)
b=(P*d1+np.float32(.5)).astype('int64')+DT
a=A1+DT+(P*x+np.float32(.5)).astype('int64')
exp=np.minimum(DT+(P*730+500)//1000+a-A1-DT,DT+(P*880+500)//1000)
assert np.max(abs(b-exp))<=1
assert min(b)>=P*830//1000+DT-2
q2=P-b-DT; q4=a-A1-DT
assert min(q2)>0; assert min(q4)>0
for skew in [-512,0,512]:
 assert np.all(a+skew+DT<b)
 assert A1+skew+DT>=DT
 assert np.all(a+skew+DT<P)
print(f'{len(x)*3} float32 duty/phase samples pass')
print('Q1 max:',float(d1.max()),'Q2 min window:',min(q2)/F*1e9,'ns')
print('Q4 range:',min(q4)/F*1e9,max(q4)/F*1e9,'ns')
print('Worst gap Q4 off -> Q2 on:',min(b+DT-(a+S))/F*1e9,'ns')
