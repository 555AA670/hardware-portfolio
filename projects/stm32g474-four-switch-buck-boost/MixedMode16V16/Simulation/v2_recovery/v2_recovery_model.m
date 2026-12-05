% v2 recovery headroom, calibrated against the actual v1 saturated data.
clear; clc
out=fileparts(mfilename('fullpath')); P=18128; clk=2.72e9; T=P/clk; dt=328/clk;
alpha=.73; lo=.10;
vin=15.95; R=20; L=15e-6; C=901e-6; rs=.035; vf=.75;
fprintf('v1 measured: Vin=15.95 V, Vout=15.75 V, Q1=.88, Q4=.15\n');
% Fit a high-side equivalent transfer drop, not an identified physical loss.
% Each case applies the same assumed drop to both controller versions.
rows=[];
for extra=[0 .55 .60 .65 .80]
 for hi=[.15 .18]
  [s,w]=steady(alpha,.25,lo,hi,vin,R,L,C,rs,vf,T,dt,extra);
  rows=[rows;extra hi s]; %#ok<AGROW>
 end
end
st=array2table(rows,'VariableNames',{'EquivalentDrop_V','D4Limit','D1','D4','Vout_V','Imean_A','Irms_A','Imin_A','Imax_A','Ripple_A','DirectFraction','Q2_us','Q4_us','VoutRipple_mV'});
disp(st); writetable(st,fullfile(out,'steady_recovery.csv'));
% An extra transfer drop fitted to the saturated, already synchronous v1
% operating point is not a measured startup loss. Validate recovery from
% that point separately instead of treating a fit as a device parameter.
rec=[];
for loss=[.55 .60 .65 .80]
 [r,z]=recover_from_ceiling(loss,alpha,vin,R,L,C,rs,vf,T,dt);
 rec=[rec;loss r]; %#ok<AGROW>
 if loss==.65, bench=z; end
 writematrix(z,fullfile(out,sprintf('recovery_%.2fV_trace.csv',loss)));
end
rt=array2table(rec,'VariableNames',{'EquivalentDrop_V','InitialVout_V','FinalVout_V','PeakAfterRelease_V','MinIL_A','MaxIL_A','FinalQ1','FinalQ4'});
disp(rt);writetable(rt,fullfile(out,'bench_recovery.csv'));
% Nominal startup and voltage-range/phase checks; an extra loss during
% startup is deliberately tested separately as a conservative sensitivity.
cases=[16 20 15 901 .035 .75 0 0 0; ...
15.75 20 15 901 .075 .95 512 0 0; 16.25 20 15 901 .075 .95 -512 0 0; ...
15.95 20 15 901 .035 .75 0 0 .55; ...
15.95 20 15 901 .035 .75 0 0 .60; ...
15.95 20 15 901 .035 .75 0 0 .65; ...
16 1e6 15 901 .035 .75 0 0 0];
result=[]; traces=cell(size(cases,1),2);
for j=1:size(cases,1)
 for k=1:2
  limits=[.15 .18]; [r,tr]=startup(cases(j,:),alpha,lo,limits(k),T,dt);
  result=[result;cases(j,:) limits(k) r]; %#ok<AGROW>
  traces{j,k}=tr; writematrix(tr,fullfile(out,sprintf('case%d_v%d_trace.csv',j,k)));
 end
end
a=array2table(result,'VariableNames',{'Vin_V','Load_ohm','L_uH','C_uF','Rseries_ohm','Vf_V','PhaseTicks','LoadStepStudy','EquivalentDrop_V','D4Limit','SyncTime_s','Vfinal_V','Vmax_V','Imax_A','SyncImin_A','FinalD1','FinalD4','StopCode','PostDisturbanceVmin','PostDisturbanceVmax'});
disp(a); writetable(a,fullfile(out,'startup_compare.csv'));
f=figure('Visible','off','Color','w','Position',[60 60 1250 750]); tl=tiledlayout(2,2,'Padding','compact');
nexttile;hold on;for cap=[.15 .18], q=st.D4Limit==cap;plot(st.EquivalentDrop_V(q),st.Vout_V(q),'-o','LineWidth',1.5);end;yline(16,'--');xlabel('Equivalent high-side drop (V)');ylabel('Vout (V)');grid on;legend('v1 D4 max15%','v2 D4 max18%','Target','Location','southwest');title('Calibrated steady-state sweep');
nexttile;hold on;for cap=[.15 .18],q=st.D4Limit==cap;plot(st.EquivalentDrop_V(q),100*st.D4(q),'-o','LineWidth',1.5);end;grid on;xlabel('Equivalent drop (V)');ylabel('Q4 duty (%)');title('Additional boost headroom, Q1 stays <=88%');
nexttile;plot(bench(:,1),bench(:,2),'LineWidth',1.4);hold on;yline(16,'--');xline(.10,':');grid on;xlabel('Time (s)');ylabel('Vout (V)');title('Recovery after Q4 ceiling release, 0.65 V fit');legend('v2 recovery','Target','Release','Location','southeast');
nexttile;q=traces{1,2};plot(q(:,1),q(:,4:5),'LineWidth',1.4);yline(0,'--');grid on;xlabel('Time (s)');ylabel('Inductor current (A)');legend('min','max','Location','best');title('v2 nominal startup');
title(tl,'16V unity-mode recovery | Q1 absolute limit unchanged');
exportgraphics(f,fullfile(out,'v2_recovery.png'),'Resolution',150);close(f);
function x=fflaw(ref,vin,alpha)
x=(ref-alpha*vin)/(vin+ref);
if x>.15, x=1-.88*vin/ref; end
end
function [r,z]=recover_from_ceiling(extra,alpha,vin,R,L,C,rs,vf,T,dt)
v=(.88*(vin-extra)-.09)/.85; i=v/(R*.85); x=.15; integ=0;
nctrl=round(.001/T); N=round(1.25/T); z=zeros(ceil(N/nctrl),5);
edge=timing(.88,x,.25,T,dt);init=NaN;vmax=-inf;imin=inf;imax=-inf;k=0;
cmin=inf;cmax=-inf;
for n=1:N
 t=(n-1)*T;
 if mod(n-1,nctrl)==0
  ff=fflaw(16,vin,alpha);e=16-v;
  if t<.10
   x=.15;integ=x-ff-.005*e;init=v;
  else
   xp=ff+.005*e+integ;xnew=min(.18,max(.10,xp));
   if xnew==xp||(xnew==.18&&e<0)||(xnew==.10&&e>0),integ=integ+.35*e*nctrl*T;end
   x=min(x+.001,max(x-.001,xnew));
  end
  d=min(.88,alpha+x);edge=timing(d,x,.25,T,dt);
  k=k+1;z(k,:)=[t v x cmin cmax];cmin=inf;cmax=-inf;
 end
 [i,v,m]=cycle(i,v,vin,R,L,C,rs,vf,T,edge,true,extra);
 cmin=min(cmin,m(5));cmax=max(cmax,m(4));
 if t>=.10,vmax=max(vmax,m(7));imin=min(imin,m(5));imax=max(imax,m(4));end
end
z=z(1:k,:);r=[init v vmax imin imax min(.88,alpha+x) x];
end
function [s,w]=steady(alpha,anchor,lo,hi,vin,R,L,C,rs,vf,T,dt,extra)
% Stabilize a synchronous converter with 1ms PI updates from an approximate
% equilibrium. These are load-conditioned comparisons, not safe startup.
v=16; x=fflaw(16,vin,alpha); i=16/R/(1-x); integ=0;
nctrl=round(.001/T); lastN=round(.02/T); accum=zeros(1,3); nall=round(.4/T);
imax=-inf; imin=inf; vmin=inf; vmax=-inf; dv=0;
for n=1:nall
    if mod(n-1,nctrl)==0
        err=16-v; xp=fflaw(16,vin,alpha)+.005*err+integ;
        x=min(hi,max(lo,xp));
        if x==xp || (x==hi && err<0) || (x==lo && err>0), integ=integ+.35*err*nctrl*T; end
        edge=timing(min(.88,alpha+x),x,anchor,T,dt);
    end
    if n==nall
        [i,v,m,w0]=cycle(i,v,vin,R,L,C,rs,vf,T,edge,true,extra);
    else
        [i,v,m]=cycle(i,v,vin,R,L,C,rs,vf,T,edge,true,extra);
    end
    if n>nall-lastN
        accum=accum+m(1:3); imax=max(imax,m(4)); imin=min(imin,m(5)); vmin=min(vmin,m(6)); vmax=max(vmax,m(7));
        dv=max(dv,m(7)-m(6));
    end
end
s=[min(.88,alpha+x) x v accum(1)/(lastN*T) sqrt(accum(2)/(lastN*T)) imin imax imax-imin accum(3)/(lastN*T) (T-edge.c1-dt)*1e6 x*T*1e6 dv*1000];
w=w0;
end

function [s,trace]=startup(p,alpha,lo,hi,T,dt)
vin=p(1); R=p(2); L=p(3)*1e-6; C=p(4)*1e-6; rs=p(5); vf=p(6); extra=p(9);
v=0; i=0; sync=false; firstSync=false; qual=0; started=NaN; x=.14; d1=0; vref=0; integ=0; code=0;
anchor=.25+p(7)/18128;
nctrl=round(.001/T); cycles=round(1.8/T); trace=zeros(ceil(cycles/nctrl),10);
peakV=0; peakI=0; syncMin=inf; k=0; blmin=inf; blmax=-inf;
cycleMin=0; cycleMax=0;
for n=1:cycles
    t=(n-1)*T;
    % The nominal run includes steps between 20 and 10 ohm, and back.
    rr=R;
    if p(8) && t>=1.35 && t<1.50, rr=10; end
    if mod(n-1,nctrl)==0
        if code==0
            if ~sync
                if qual==0, d1=max(0,min(.88, (t-.010)*1.5)); end
                x=.14;
                if (v>=14.95 || (qual>0 && v>=14.90)) && v/rr>=.70, qual=qual+1; else, qual=0; end
                if qual>=10
                    sync=true; firstSync=true; started=t;
                    % Start at the measured output, not a stepped-up reference.
                    % Match average volt-seconds with a nominal loss estimate.
                    % This prevents an LC ring at synchronous entry.
                    vref=v;
                    ff=fflaw(vref,vin,alpha);
                    loss=.85*4*dt/T+.055*(v/rr)/(1-ff);
                    x=min(hi,max(lo,ff+loss/(vin+vref)));
                    integ=x-ff-.005*(vref-v);
                    d1=min(.88,alpha+x);
                elseif t> .80
                    code=17; % failure to qualify a loaded synchronous handoff
                end
            else
                vref=min(16,vref+4*nctrl*T);
                ff=fflaw(vref,vin,alpha);
                err=vref-v; xp=ff+.005*err+integ;
                xnew=max(lo,min(hi,xp));
                if xnew==xp || (xnew==hi&&err<0) || (xnew==lo&&err>0), integ=integ+.35*err*nctrl*T; end
                x=min(x+.001,max(x-.001,xnew)); % at most 0.1% per ms
                d1=min(.88,alpha+x);
                if v/rr<.65, code=17; end
            end
        end
        if code==0, edge=timing(d1,x,anchor,T,dt); end
        k=k+1; trace(k,:)=[t v vref cycleMin cycleMax d1 x double(sync) code rr]; cycleMin=inf; cycleMax=-inf;
    end
    if code~=0
        % Output disabled, decay via load. Body diode transfer from input is
        % blocked by Q1. Capture stop code; do not pretend it is regulation.
        i=0; v=v*exp(-T/(rr*C));
    else
        % At actual handoff the new preloads take effect at the boundary.
        % Q3 can be enabled a little later than that boundary (conservative
        % approximately 0.20T after it); model the partial first gate pulse.
        ss=double(sync);
        if firstSync, ss=2; firstSync=false; end
        [i,v,m]=cycle(i,v,vin,rr,L,C,rs,vf,T,edge,ss,extra);
        peakI=max(peakI,m(4)); peakV=max(peakV,m(7));
        cycleMin=min(cycleMin,m(5)); cycleMax=max(cycleMax,m(4));
        if sync, syncMin=min(syncMin,m(5)); end
        if t>1.3 && code==0, blmin=min(blmin,m(6)); blmax=max(blmax,m(7)); end
        if m(7)>17.2, code=3; elseif m(4)>3.0, code=2; end
    end
end
trace=trace(1:k,:);
s=[started v peakV peakI syncMin d1 x code blmin blmax];
end

function e=timing(d1,d4,anchor,T,dt)
% Quantize to HRTIM timer ticks, preserving the existing 328-count
% deadtime compensation. Q1 and Q4 are independent output-1 waveforms.
tick=T/18128;
b=round(d1*T/tick)*tick;
if d1==0, c1=0; else, c1=b+dt; end
a1=round(anchor*T/tick)*tick;
a3=a1+dt+round(d4*T/tick)*tick;
assert(a3+dt < T && c1+dt<T);
ev=unique(sort([0 dt c1 c1+dt a1 a1+dt a3 a3+dt T]));
segs=zeros(64,6); k=0;
for j=1:numel(ev)-1
    t0=ev(j); t1=ev(j+1); len=t1-t0;
    if len<=0 || t0>=T, continue; end
    tm=(t0+t1)/2;
    q1=c1>0&&tm>=dt&&tm<c1; q2=c1==0||tm>=c1+dt;
    q4=tm>=a1+dt&&tm<a3; q3=tm<a1||tm>=a3+dt;
    assert(~(q1&&q2) && ~(q3&&q4));
    ns=ceil(len/500e-9); h=len/ns;
    for n=1:ns
        k=k+1; segs(k,:)=[t0+n*h h q1 q2 q3 q4];
    end
end
e.c1=c1; e.segs=segs(1:k,:);
end

function [i,v,stat,w]=cycle(i,v,vin,R,L,C,rs,vf,T,e,sync,extra)
% State-dependent body diode connections. Positive IL flows SW1 -> SW2.
% Both deadtime paths present; during async intervals Q3 body diode
% prevents current reversal. Each event interval is split to <=250ns.
segs=e.segs;
isum=0; i2sum=0; direct=0; imax=i; imin=i; vmin=v; vmax=v;
capture=nargout>3; if capture, w=zeros(64,7); w(1,:)=[0 i v 0 0 0 0]; nw=1; else, w=[]; end
for j=1:size(segs,1)
        h=segs(j,2); q1=segs(j,3); q2=segs(j,4);
        q3=sync&&segs(j,5)&&(sync~=2||segs(j,1)-h>=.20*T); q4=segs(j,6);
        if q1, vl=vin-extra; elseif q2, vl=0; elseif i>=0, vl=-vf; else, vl=vin+vf; end
        if q4, vr=0; out=false; elseif q3, vr=v; out=true; elseif i>=0, vr=v+vf; out=true; else, vr=-vf; out=false; end
        dv=(vl-vr-rs*i)/L;
        i2=i+h*dv;
        if ~q3 && ~q4 && i>=0 && i2<0, i2=0; end
        im=.5*(i+i2);
        vm=v+h*((out*im-v/R)/C);
        isum=isum+h*im; i2sum=i2sum+h*(i*i+i*i2+i2*i2)/3; direct=direct+h*(q1&&q3);
        i=i2; v=vm; imax=max(imax,i); imin=min(imin,i); vmin=min(vmin,v); vmax=max(vmax,v);
        if capture, nw=nw+1; w(nw,:)=[segs(j,1) i v q1 q2 q3 q4]; end
end
stat=[isum i2sum direct imax imin vmin vmax];
if capture,w=w(1:nw,:);end
end
