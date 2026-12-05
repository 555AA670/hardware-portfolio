here=fileparts(mfilename('fullpath'));
a=readtable(fullfile(here,'v11_bench_10ohm.csv'));b=readtable(fullfile(here,'v14_bench_10ohm.csv'));
a=a(a.elapsed_s<=60,:);b=b(b.elapsed_s<=60,:);
fig=figure('Visible','off','Color','w','Position',[100 100 1240 740]);
tiledlayout(2,1,'TileSpacing','compact');
nexttile;plot(a.elapsed_s,a.v/1000,'Color',[.82 .24 .15],'LineWidth',1.2);hold on;plot(b.elapsed_s,b.v/1000,'Color',[.09 .36 .74],'LineWidth',1.4);yline(36,'k:');grid on;xlim([0 60]);ylim([35.65 36.55]);ylabel('Vout feedback / V');title('Same 60 s: v11 669 mVpp vs v14 49 mVpp');legend('v11 integer PI','v14 Q16 PI','36 V target');
nexttile;plot(a.elapsed_s,a.d,'Color',[.82 .24 .15]);hold on;plot(b.elapsed_s,b.d,'Color',[.09 .36 .74]);grid on;xlim([0 60]);xlabel('Elapsed time after full redistribution / s');ylabel('Base duty command / %');legend('v11','v14');title('Duty telemetry (rounded to 0.1%, v14 uses fine CMP internally)');
sgtitle('48 V to 36 V, 10 ohm, UART telemetry at 250 ms');
exportgraphics(fig,fullfile(here,'v11_v14_bench_comparison.png'),'Resolution',160);close(fig);
