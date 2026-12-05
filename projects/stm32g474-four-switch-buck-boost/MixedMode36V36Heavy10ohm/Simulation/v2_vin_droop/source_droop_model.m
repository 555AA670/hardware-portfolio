% Empirical board-input droop study, not an identified physical PSU model.
% User measured Vin=35.483 V at stop, with source nominal ~36.16 V.
clear;clc
out=fileparts(mfilename('fullpath'));T=18128/2.72e9;dt=328/2.72e9;alpha=.73;lo=.10;hi=.18;
% Vsource/Rload/LuH/Cout_uF/seriesR/Vf/skew/step/extraDrop/Rsource/Cin/runUV
cases=[36.16 10 15 901 .035 .75 0 0 1.5 .10 470 35.5; ...
36.16 10 15 901 .035 .75 0 0 1.5 .20 470 35.5; ...
36.16 10 15 901 .035 .75 0 0 1.5 .20 470 34.5; ...
36.16 10 15 901 .035 .75 0 0 1.5 .25 880 34.5; ...
36.16 10 15 901 .035 .75 0 0 .65 .20 470 34.5; ...
36.16 10 15 901 .035 .75 0 0 2.2 .20 470 34.5; ...
36.16 10 15 901 .035 .75 0 0 1.5 .50 470 34.5; ...
36.16 1e6 15 901 .035 .75 0 0 0 .20 470 34.5];
rows=[]; tr=cell(size(cases,1),1);
for j=1:size(cases,1)
 [q,z]=startup(cases(j,:),alpha,lo,hi,T,dt);rows=[rows;cases(j,:) q];tr{j}=z;
 writematrix(z,fullfile(out,sprintf('case%d.csv',j)));
end
a=array2table(rows,'VariableNames',{'Vsource','Load_ohm','L_uH','Cout_uF','Rseries','Vf','Phase','Step','EquivalentDrop','Rsource','Cin_uF','RunUV','SyncTime_s','Vfinal_V','Vmax_V','ILPeak_A','ADCpeak_A','SyncILMin_A','FinalQ1','FinalQ4','StopCode','PostVmin','PostVmax','MinVin','FinalVin','SourceMax_A'});
disp(a);writetable(a,fullfile(out,'results.csv'));
f=figure('Visible','off','Color','w','Position',[40 40 1100 720]);tl=tiledlayout(2,1);
nexttile;plot(tr{2}(:,1),tr{2}(:,11),'LineWidth',1.5);hold on;plot(tr{3}(:,1),tr{3}(:,11),'LineWidth',1.5);yline(35.5,'--');yline(34.5,':');grid on;ylabel('Board Vin (V)');legend('Old guard','Separated run guard','Old threshold','New run threshold','Location','best');title('Consider 0.20 ohm source path, 1.5 V equivalent transfer loss');
nexttile;plot(tr{2}(:,1),tr{2}(:,2),'LineWidth',1.5);hold on;plot(tr{3}(:,1),tr{3}(:,2),'LineWidth',1.5);yline(36,'--');grid on;xlabel('Time (s)');ylabel('Vout (V)');legend('Old guard','Separated run guard','Target','Location','best');
title(tl,'10 ohm source-droop sensitivity');exportgraphics(f,fullfile(out,'source_droop_comparison.png'),'Resolution',150);close(f);
function x=fflaw(ref,vin,alpha)
x=(ref-alpha*vin)/(vin+ref);
if x>.15, x=1-.88*vin/ref; end
end
function [s,trace]=startup(p,alpha,lo,hi,T,dt)
vin=p(1); R=p(2); L=p(3)*1e-6; C=p(4)*1e-6; rs=p(5); vf=p(6); extra=p(9); vsrc=vin; rsrc=p(10); cin=p(11)*1e-6; runmin=p(12); vmin=vin; sourceMax=0;
v=0; i=0; sync=false; firstSync=false; qual=0; started=NaN; x=.14; d1=0; vref=0; integ=0; code=0;
anchor=.25+p(7)/18128;
nctrl=round(.001/T); cycles=round(1.8/T); trace=zeros(ceil(cycles/nctrl),12);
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
        k=k+1; trace(k,:)=[t v vref cycleMin cycleMax d1 x double(sync) code rr vin sourceMax]; cycleMin=inf; cycleMax=-inf;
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
        isrc=min(5,max(0,(vsrc-vin)/rsrc)); sourceMax=max(sourceMax,isrc);
        vin=vin+T*(isrc-m(9))/cin; vmin=min(vmin,vin);
        cycleMin=min(cycleMin,m(5)); cycleMax=max(cycleMax,m(4));
        if sync, syncMin=min(syncMin,m(5)); end
        if t>1.3 && code==0, blmin=min(blmin,m(6)); blmax=max(blmax,m(7)); end
if vin<runmin||vin>36.5,code=4;elseif m(7)>39, code=3; elseif m(8)>5.5, code=2; elseif m(4)>8.0, code=99; elseif v/rr>4.50||(~sync&&v>=37&&v/rr<2.90),code=17;end
    end
end
trace=trace(1:k,:);
s=[started v peakV peakI adcPeak syncMin d1 x code blmin blmax vmin vin sourceMax];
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
isum=0; i2sum=0; direct=0; adc=0; iinavg=0; imax=i; imin=i; vmin=v; vmax=v;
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
        isum=isum+h*im; iinavg=iinavg+h*q1*im/T; i2sum=i2sum+h*(i*i+i*i2+i2*i2)/3; direct=direct+h*(q1&&q3);
        i=i2; v=vm; if segs(j,7),adc=adc+q1*max(0,i)/4;end; imax=max(imax,i); imin=min(imin,i); vmin=min(vmin,v); vmax=max(vmax,v);
        if capture, nw=nw+1; w(nw,:)=[segs(j,1) i v q1 q2 q3 q4]; end
end
stat=[isum i2sum direct imax imin vmin vmax adc iinavg];
if capture,w=w(1:nw,:);end
end
