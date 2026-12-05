% Linear sampled-data stability screen of synchronous voltage feedback.
% Includes load, winding resistance, effective ESR, L/C tolerances and one
% extra-sample control delay. Actual switching/limits tested in C model.
clear;clc;
out=fileparts(mfilename('fullpath'));
gains=[5 .02;10 .20;12 .40;15 .60;12 .80]; % Kp permille/V; Ki permille/V/ms
rows=[];
for gi=1:size(gains,1)
 kp=gains(gi,1)/1000;ki=gains(gi,2); % duty fraction/V and duty fraction/(V*s)
 for L=[15e-6 22e-6]
  for C=[450e-6 901e-6]
   for R=[9.8 10 11]
    for DCR=[.015 .03 .08]
     for ESR=[.005 .010 .020]
      for vg=[30 40 48]
       for Ts=[.001 .00125]
        for delay=[0 1]
         den=1+ESR/R; co=[ESR/den 1/den];
         A=[-DCR/L-co(1)/L -co(2)/L;(1-co(1)/R)/C -co(2)/(R*C)]; B=[vg/L;0];
         ex=expm([A B;0 0 0]*Ts); Ad=ex(1:2,1:2);Bd=ex(1:2,3);
         F=.875;H=1-F;N=4+delay;cl=zeros(N);
         for j=1:N
          s=zeros(N,1);s(j)=1;xf=s(1:2);f=F*s(3)+H*co*xf;integ=s(4)-ki*Ts*f;u=integ-kp*f;
          if delay,uplant=s(5);else,uplant=u;end
          ns=[Ad*xf+Bd*uplant;f;integ];if delay,ns=[ns;u];end
          cl(:,j)=ns;
         end
         p=eig(cl);rad=max(abs(p));
         rows(end+1,:)=[gains(gi,:),L*1e6,C*1e6,R,DCR,ESR,vg,Ts*1e3,delay,rad]; %#ok<SAGROW>
        end
       end
      end
     end
    end
   end
  end
 end
end
T=array2table(rows,'VariableNames',{'Kp_permille_V','Ki_permille_V_ms','L_uH','C_uF','load_ohm','series_ohm','ESR_ohm','gain_V','sample_ms','extra_sample_delay','pole_radius'});
writetable(T,fullfile(out,'discrete_stability.csv'));
fid=fopen(fullfile(out,'discrete_stability.txt'),'w');
for gi=1:size(gains,1)
 a=T(T.Kp_permille_V==gains(gi,1)&T.Ki_permille_V_ms==gains(gi,2),:);[r,ix]=max(a.pole_radius);
 fprintf(fid,'Kp %.1f Ki %.2f: %d/%d stable; worst pole radius %.8f; worst case L %.0fuH C %.0fuF R %.1f Rser %.3f ESR %.3f Vg %.0f Ts %.2fms delay %d.\n',gains(gi,:),sum(a.pole_radius<1),height(a),r,a.L_uH(ix),a.C_uF(ix),a.load_ohm(ix),a.series_ohm(ix),a.ESR_ohm(ix),a.gain_V(ix),a.sample_ms(ix),a.extra_sample_delay(ix));
end
fclose(fid);disp(fileread(fullfile(out,'discrete_stability.txt')));
