% 36 V equal-ratio mixed mode, 10 ohm: reuse the 16V-v2 switching and split-range law.
clear;clc
out=fileparts(mfilename('fullpath'));P=18128;T=P/2.72e9;dt=328/2.72e9;
alpha=.73;lo=.10;hi=.18;
cases=[36 10 15 901 .035 .75 0 0 0; ...
35.5 10 15 901 .075 .95 512 0 0;36.5 10 15 901 .075 .95 -512 0 0; ...
36 10 12 450 .075 .95 0 0 0;36 10 22 901 .035 .75 0 0 0; ...
36 10 15 901 .035 .75 0 0 .65;36 10 15 901 .035 .75 0 0 1.5;36 10 15 901 .035 .75 0 0 2.2; ...
36 1e6 15 901 .035 .75 0 0 0];
result=[]; traces=cell(size(cases,1),1);
for j=1:size(cases,1)
 [r,tr]=startup(cases(j,:),alpha,lo,hi,T,dt);
 result=[result;cases(j,:) r];traces{j}=tr;
 writematrix(tr,fullfile(out,sprintf('startup_%d.csv',j)));
end
a=array2table(result,'VariableNames',{'Vin_V','Load_ohm','L_uH','C_uF','Rseries_ohm','Vf_V','PhaseTicks','LoadStepStudy','EquivalentDrop_V','SyncTime_s','Vfinal_V','Vmax_V','Imax_A','IinADCpeak_A','SyncImin_A','FinalD1','FinalD4','StopCode','PostDisturbanceVmin','PostDisturbanceVmax'});
disp(a);writetable(a,fullfile(out,'startup_results.csv'));
rs=[];
for d=[0 .65 1.5 2.2 2.6]
 [s,w]=steady(alpha,.25,lo,hi,36,10,15e-6,901e-6,.035,.75,T,dt,d);
 rs=[rs;d s];
 if d==1.5, sw=w; end
end
st=array2table(rs,'VariableNames',{'EquivalentDrop_V','D1','D4','Vout_V','Imean_A','Irms_A','Imin_A','Imax_A','Ripple_A','DirectFraction','Q2_us','Q4_us','VoutRipple_mV'});
disp(st);writetable(st,fullfile(out,'steady_results.csv'));
f=figure('Visible','off','Color','w','Position',[50 50 1200 760]);tl=tiledlayout(2,2,'Padding','compact');
nexttile;plot(traces{1}(:,1),traces{1}(:,2),'LineWidth',1.5);hold on;plot(traces{7}(:,1),traces{7}(:,2),'LineWidth',1.5);yline(36,'--');grid on;xlabel('Time (s)');ylabel('Vout (V)');legend('Nominal','1.5 V equivalent drop','Target','Location','southeast');title('Startup and reference ramp');
nexttile;plot(traces{1}(:,1),traces{1}(:,4:5),'LineWidth',1.2);grid on;yline(0,'--');xlabel('Time (s)');ylabel('Inductor current (A)');title('Nominal cycle min/max');legend('min','max','Location','best');
nexttile;plot(sw(:,1)*1e6,sw(:,2),'LineWidth',1.5);grid on;xlabel('Time (us)');ylabel('Inductor current (A)');title('Steady, equivalent 1.5 V drop');
nexttile;plot(st.EquivalentDrop_V,100*st.D1,'-o',st.EquivalentDrop_V,100*st.D4,'-o','LineWidth',1.5);grid on;xlabel('Equivalent transfer drop (V)');ylabel('Duty (%)');legend('Q1','Q4','Location','best');title('Split-range headroom');
title(tl,'36 V to 36 V, 10 ohm | 150.04 kHz, 120.59 ns');
exportgraphics(f,fullfile(out,'mixed36_10ohm_simulation.png'),'Resolution',150);close(f);
function x=fflaw(ref,vin,alpha)
x=(ref-alpha*vin)/(vin+ref);
if x>.15, x=1-.88*vin/ref; end
end
function [s,w]=steady(alpha,anchor,lo,hi,vin,R,L,C,rs,vf,T,dt,extra)
% Stabilize a synchronous converter with 1ms PI updates from an approximate
% equilibrium. These are load-conditioned comparisons, not safe startup.
v=36; x=fflaw(36,vin,alpha); i=36/R/(1-x); integ=0;
nctrl=round(.001/T); lastN=round(.02/T); accum=zeros(1,3); nall=round(.7/T);
imax=-inf; imin=inf; vmin=inf; vmax=-inf; dv=0;
for n=1:nall
    if mod(n-1,nctrl)==0
        err=36-v; xp=fflaw(36,vin,alpha)+.005*err+integ;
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
peakV=0; peakI=0; adcPeak=0; syncMin=inf; k=0; blmin=inf; blmax=-inf;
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
                if (v>=33.60 || (qual>0 && v>=33.45)) && v/rr>=3.20, qual=qual+1; else, qual=0; end
                if qual>=10
                    sync=true; firstSync=true; started=t;
                    % Start at the measured output, not a stepped-up reference.
                    % Match average volt-seconds with a nominal loss estimate.
                    % This prevents an LC ring at synchronous entry.
                    vref=v;
                    ff=fflaw(vref,vin,alpha);
                    % Estimate the actual mean inductor volt-second loss
                    % from the settled diode-mode command, then remove the
                    % estimated Q3 diode drop on its future channel interval.
                    % This automatically tracks an unknown transfer loss.
                    async_hi=1-.14;
                    loss=d1*vin-async_hi*v-.80*(async_hi-2*dt/T);
                    loss=min(3.0,max(0.0,loss));
                    x=(vref+loss-alpha*vin)/(vin+vref);
                    if x>.15, x=1-(.88*vin-loss)/vref; end
                    x=min(hi,max(lo,x));
                    integ=x-ff-.005*(vref-v);
                    d1=min(.88,alpha+x);
                elseif t> .80
                    code=17; % failure to qualify a loaded synchronous handoff
                end
            else
                vref=min(36,vref+4*nctrl*T);
                ff=fflaw(vref,vin,alpha);
                err=vref-v; xp=ff+.005*err+integ;
                xnew=max(lo,min(hi,xp));
                if xnew==xp || (xnew==hi&&err<0) || (xnew==lo&&err>0), integ=integ+.35*err*nctrl*T; end
                x=min(x+.001,max(x-.001,xnew)); % at most 0.1% per ms
                d1=min(.88,alpha+x);
                if v/rr<2.90||v<31.5, code=17; end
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
        peakI=max(peakI,m(4)); peakV=max(peakV,m(7)); adcPeak=max(adcPeak,m(8));
        cycleMin=min(cycleMin,m(5)); cycleMax=max(cycleMax,m(4));
        if sync, syncMin=min(syncMin,m(5)); end
        if t>1.3 && code==0, blmin=min(blmin,m(6)); blmax=max(blmax,m(7)); end
if m(7)>39, code=3; elseif m(8)>5.5, code=2; elseif m(4)>8.0, code=99; elseif v/rr>4.50||(~sync&&v>=37&&v/rr<2.90),code=17;end
    end
end
trace=trace(1:k,:);
s=[started v peakV peakI adcPeak syncMin d1 x code blmin blmax];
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
ap=[3000 4600 6200 7800]*tick; ev=unique(sort([0 dt c1 c1+dt a1 a1+dt a3 a3+dt T ap]));
segs=zeros(64,7); k=0;
for j=1:numel(ev)-1
    t0=ev(j); t1=ev(j+1); len=t1-t0;
    if len<=0 || t0>=T, continue; end
    tm=(t0+t1)/2;
    q1=c1>0&&tm>=dt&&tm<c1; q2=c1==0||tm>=c1+dt;
    q4=tm>=a1+dt&&tm<a3; q3=tm<a1||tm>=a3+dt;
    assert(~(q1&&q2) && ~(q3&&q4));
    ns=ceil(len/500e-9); h=len/ns;
    for n=1:ns
        k=k+1; et=t0+n*h; segs(k,:)=[et h q1 q2 q3 q4 any(abs(et-ap)<1e-13)];
    end
end
e.c1=c1; e.segs=segs(1:k,:);
end

function [i,v,stat,w]=cycle(i,v,vin,R,L,C,rs,vf,T,e,sync,extra)
% State-dependent body diode connections. Positive IL flows SW1 -> SW2.
% Both deadtime paths present; during async intervals Q3 body diode
% prevents current reversal. Each event interval is split to <=250ns.
segs=e.segs;
isum=0; i2sum=0; direct=0; adc=0; imax=i; imin=i; vmin=v; vmax=v;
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
        i=i2; v=vm; if segs(j,7),adc=adc+q1*max(0,i)/4;end; imax=max(imax,i); imin=min(imin,i); vmin=min(vmin,v); vmax=max(vmax,v);
        if capture, nw=nw+1; w(nw,:)=[segs(j,1) i v q1 q2 q3 q4]; end
end
stat=[isum i2sum direct imax imin vmin vmax adc];
if capture,w=w(1:nw,:);end
end
