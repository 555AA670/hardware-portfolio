% Four-switch FSBB unity-gain study, 150.04 kHz. All voltages/currents SI.
% This is a switching-level model, not a device parasitic/SPICE model.
clear; clc
out=fileparts(mfilename('fullpath'));
P=18128; clk=2.72e9; dt=328/clk; T=P/clk;
alpha=.73; xmin=.10; xmax=.15;
fprintf('PWM %.3f kHz, deadtime %.3f ns\n',1/T/1e3,dt*1e9);

% Compare fixed-bias and diagonal modulation at the same load and voltage.
% Calculations include both legs' blanking and forward diode paths.
rows=[];
for R=[20 10]
    for L=[15e-6 22e-6]
        for kind=[0 1]
            if kind==0, a=0; anchor=0; lo=.4; hi=.6; else, a=alpha; anchor=.25; lo=xmin; hi=xmax; end
            [stats,w]=steady(a,anchor,lo,hi,16,R,L,901e-6,.035,.75,T,dt);
            rows=[rows; kind R 1e6*L stats]; %#ok<AGROW>
            if R==20 && L==15e-6
                if kind==0, classic=w; else, bias=w; end
            end
        end
    end
end
st=array2table(rows,'VariableNames',{'Bias','Load_ohm','L_uH','D1','D4','Vout_V','Imean_A','Irms_A','Imin_A','Imax_A','Ripple_A','DirectFraction','Q2_us','Q4_us','VoutRipple_mV'});
writetable(st,fullfile(out,'steady_comparison.csv')); disp(st);

% Startup, handoff to synchronous mixed mode, and small load/input disturbances.
% Use an explicit reference ramp and a single PI output x. Q3 remains off until
    % Vout has reached 14.95V and Iout>=0.70A for 10ms. Never enable Q3 unloaded.
% The model monitors actual IL for validation, not for control decisions.
% Last two columns: relative A timer phase in ticks and exploratory load
% step flag. Step case intentionally bypasses the 20-ohm-only firmware guard.
cases=[16 20 15 901 .035 .75 0 0; 16 10 15 901 .035 .75 0 0; ...
       16 20 12 450 .075 .95 0 0; 16 20 22 901 .035 .75 0 0; ...
       15.75 20 15 901 .075 .95 0 0; 16.25 20 15 901 .075 .95 0 0; ...
       16 1e6 15 901 .035 .75 0 0; ...
       16 20 15 901 .035 .75 512 0; 16 20 15 901 .035 .75 -512 0; ...
       16 20 15 901 .035 .75 0 1];
result=[]; traces=cell(size(cases,1),1);
for j=1:size(cases,1)
    [q,trace]=startup(cases(j,:),alpha,xmin,xmax,T,dt);
    result=[result; cases(j,:) q]; %#ok<AGROW>
    traces{j}=trace;
    writematrix(trace,fullfile(out,sprintf('case%d_trace.csv',j)));
end
tr=array2table(result,'VariableNames',{'Vin_V','Load_ohm','L_uH','C_uF','Rseries_ohm','Vf_V','PhaseTicks','LoadStepStudy','SyncTime_s','Vfinal_V','Vmax_V','Imax_A','SyncImin_A','FinalD1','FinalD4','StopCode','PostDisturbanceVmin','PostDisturbanceVmax'});
writetable(tr,fullfile(out,'startup_results.csv')); disp(tr);

f=figure('Visible','off','Color','w','Position',[50 50 1250 820]); t=tiledlayout(2,2);
nexttile; plot(classic(:,1)*1e6,classic(:,2),'LineWidth',1.5); hold on; plot(bias(:,1)*1e6,bias(:,2),'LineWidth',1.5); yline(0,'--'); grid on; xlabel('Time (us)'); ylabel('Inductor current (A)'); title('16 to 16 V, 20 ohm: switching current'); legend('Diagonal','Bias mixed mode','Location','best');
nexttile; stairs(bias(:,1)*1e6,bias(:,4:7)+[6 4 2 0],'LineWidth',1.2); xlabel('Time (us)'); ylabel('Gate commands (offset)'); yticks([.5 2.5 4.5 6.5]); yticklabels({'Q4','Q3','Q2','Q1'}); grid on; title('Bias modulation: non-overlapping low-side windows'); ylim([-.2 7.5]);
nexttile; a=traces{1}; plot(a(:,1),a(:,2),'LineWidth',1.4); hold on; plot(a(:,1),a(:,3),'--'); yline(16,':'); grid on; xlabel('Time (s)'); ylabel('Voltage (V)'); title('20 ohm startup and reference ramp'); legend('Vout','Vref','Target','Location','best');
nexttile; plot(a(:,1),a(:,4:5),'LineWidth',1.25); yline(0,'--'); grid on; xlabel('Time (s)'); ylabel('Inductor current (A)'); title('Cycle min/max during startup, fixed 20 ohm'); legend('Minimum','Maximum','Location','best');
title(t,'Four-switch Buck-Boost unity-mode comparison | 150.04 kHz');
exportgraphics(f,fullfile(out,'mixed_mode_simulation.png'),'Resolution',150); close(f);

function [s,w]=steady(alpha,anchor,lo,hi,vin,R,L,C,rs,vf,T,dt)
% Stabilize a synchronous converter with 1ms PI updates from an approximate
% equilibrium. These are load-conditioned comparisons, not safe startup.
v=16; x=(16-alpha*vin)/(16+vin); i=16/R/(1-x); integ=0;
nctrl=round(.001/T); lastN=round(.02/T); accum=zeros(1,3); nall=round(.4/T);
imax=-inf; imin=inf; vmin=inf; vmax=-inf; dv=0;
for n=1:nall
    if mod(n-1,nctrl)==0
        err=16-v; xp=(16-alpha*vin)/(16+vin)+.005*err+integ;
        x=min(hi,max(lo,xp));
        if x==xp || (x==hi && err<0) || (x==lo && err>0), integ=integ+.35*err*nctrl*T; end
        edge=timing(alpha+x,x,anchor,T,dt);
    end
    if n==nall
        [i,v,m,w0]=cycle(i,v,vin,R,L,C,rs,vf,T,edge,true);
    else
        [i,v,m]=cycle(i,v,vin,R,L,C,rs,vf,T,edge,true);
    end
    if n>nall-lastN
        accum=accum+m(1:3); imax=max(imax,m(4)); imin=min(imin,m(5)); vmin=min(vmin,m(6)); vmax=max(vmax,m(7));
        dv=max(dv,m(7)-m(6));
    end
end
s=[alpha+x x v accum(1)/(lastN*T) sqrt(accum(2)/(lastN*T)) imin imax imax-imin accum(3)/(lastN*T) (T-edge.c1-dt)*1e6 x*T*1e6 dv*1000];
w=w0;
end

function [s,trace]=startup(p,alpha,lo,hi,T,dt)
vin=p(1); R=p(2); L=p(3)*1e-6; C=p(4)*1e-6; rs=p(5); vf=p(6);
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
                    ff=(vref-alpha*vin)/(vin+vref);
                    loss=.85*4*dt/T+.055*(v/rr)/(1-ff);
                    x=min(hi,max(lo,ff+loss/(vin+vref)));
                    integ=x-ff-.005*(vref-v);
                    d1=alpha+x;
                elseif t> .80
                    code=17; % failure to qualify a loaded synchronous handoff
                end
            else
                vref=min(16,vref+4*nctrl*T);
                ff=(vref-alpha*vin)/(vin+vref);
                err=vref-v; xp=ff+.005*err+integ;
                xnew=max(lo,min(hi,xp));
                if xnew==xp || (xnew==hi&&err<0) || (xnew==lo&&err>0), integ=integ+.35*err*nctrl*T; end
                x=min(x+.001,max(x-.001,xnew)); % at most 0.1% per ms
                d1=alpha+x;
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
        [i,v,m]=cycle(i,v,vin,rr,L,C,rs,vf,T,edge,ss);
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

function [i,v,stat,w]=cycle(i,v,vin,R,L,C,rs,vf,T,e,sync)
% State-dependent body diode connections. Positive IL flows SW1 -> SW2.
% Both deadtime paths present; during async intervals Q3 body diode
% prevents current reversal. Each event interval is split to <=250ns.
segs=e.segs;
isum=0; i2sum=0; direct=0; imax=i; imin=i; vmin=v; vmax=v;
capture=nargout>3; if capture, w=zeros(64,7); w(1,:)=[0 i v 0 0 0 0]; nw=1; else, w=[]; end
for j=1:size(segs,1)
        h=segs(j,2); q1=segs(j,3); q2=segs(j,4);
        q3=sync&&segs(j,5)&&(sync~=2||segs(j,1)-h>=.20*T); q4=segs(j,6);
        if q1, vl=vin; elseif q2, vl=0; elseif i>=0, vl=-vf; else, vl=vin+vf; end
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
