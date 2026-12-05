p=fileparts(mfilename('fullpath'));
fns={'buck48-36-10ohm-v14-telemetry.csv','boost30-36-10ohm-telemetry.csv','mixed36-10ohm-v1-telemetry.csv'};
labels={'Buck 48 to 36 V','Boost 30 to 36 V','Mixed 36 to 36 V'};
cc=[.10 .42 .72; .17 .66 .43; .86 .29 .15];
f=figure('Visible','off','Color','w','Position',[40 40 1280 840]);tl=tiledlayout(2,2,'Padding','compact');
a=gobjects(4,1);for j=1:4,a(j)=nexttile;hold(a(j),'on');grid(a(j),'on');xlabel(a(j),'Elapsed time (s)');end
for j=1:3
 t=readtable(fullfile(p,fns{j}));x=t.elapsed_s;
 plot(a(1),x,t.Vout_V,'LineWidth',1.3,'Color',cc(j,:));
 plot(a(2),x,t.Pout_est_W,'LineWidth',1.3,'Color',cc(j,:));
 plot(a(3),x,t.NTC0_C,'LineWidth',1.3,'Color',cc(j,:));
 plot(a(4),x,t.NTC1_C,'LineWidth',1.3,'Color',cc(j,:));
end
title(a(1),'Output voltage');ylabel(a(1),'V');ylim(a(1),[0 39]);yline(a(1),36,'--','HandleVisibility','off');legend(a(1),labels,'Location','southeast');
title(a(2),'Board-estimated output power');ylabel(a(2),'W');ylim(a(2),[0 144]);legend(a(2),labels,'Location','southeast');
title(a(3),'NTC0 temperature');ylabel(a(3),'deg C');
title(a(4),'NTC1 temperature');ylabel(a(4),'deg C');legend(a(4),labels,'Location','northwest');
title(tl,'Separate 10 ohm bench tests | Buck, Boost and mixed-mode | Not automatic mode transitions');
exportgraphics(f,fullfile(p,'..','..','images','20261205','three-mode-validation.png'),'Resolution',150);close(f);
