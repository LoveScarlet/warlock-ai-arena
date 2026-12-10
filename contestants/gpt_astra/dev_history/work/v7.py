from pathlib import Path
d=Path('work/v2.inc').read_text()
def rep(a,b):
 global d
 if a not in d:raise RuntimeError(a[:50])
 d=d.replace(a,b)
rep('    GameInfo info;', '''    struct Style {
        double center=1., spacing=1., rune=1., drive=1., surprise=1., late=1., hunt=1.;
    };
    Style style;
    GameInfo info;''')
rep('    double safestDepth=0;', '''    double runeReward=1, relativeSpace=1;
    Vec refuge{};int refugeTick=-100;
    std::vector<Vec> intercepts;
    double bestMargin=0;''')
rep('-.45*length(p-home) - .34*length(p)', '''-style.center*(.45*length(p-home)+.34*length(p))
               -style.late*2.7*std::max(0.,.6-d)''')
rep('double safeRange=rangePref[e];', '''double safeRange=rangePref[e]*style.spacing;''')
rep('v-=close*(enemies.size()>1?2.7:1.55);','''v-=close*(enemies.size()>1?2.45*relativeSpace:1.55);''')
rep('if(e==focus && enemies.size()==1) v-=1.24*std::max(0.,dist-safeRange-2.6);','''if(e==focus && enemies.size()==1) v-=style.drive*1.24*std::max(0.,dist-safeRange-2.6);''')
rep('v-=.65*std::max(0.,std::min(nearby+1.,15.)-dist);','''v-=style.hunt*.88*relativeSpace*std::max(0.,std::min(nearby+1.,15.)-dist);''')
rep('v-=std::min(30.,dist)*(1.55+std::min(30.,missing)*.055);','''v-=style.rune*runeReward*std::min(30.,dist)*(1.55+std::min(30.,missing)*.055);''')
rep('style+=.55*std::min(surprise,6.);','style+=this->style.surprise*.55*std::min(surprise,6.);')
rep('        makeHazards(); Route path;', '''        relativeSpace=clamp((obs.radius-2.)/13.,.10,1.);
        runeReward=1.;
        if(!obs.runes.empty()) {
            const Vec r=obs.runes.front().pos;
            double od=length(r-me.pos), rival=1e5;
            for(int e:enemies) rival=std::min(rival,length(expected(e,4)-r));
            runeReward=clamp(1.15+.085*(rival-od),.44,1.4);
        }
        makeHazards(); Route path;''')
# Retain the direct rush, and reserve escape uses for otherwise costly lava exposure.
rep('            if(s==SHIELD) continue;', '''            if(s==RUSH && (depth(me.pos,obs.radius,obs.tick+3)<0||depth(path.end,obs.radius,obs.tick+18)<-1.2)) {
                for(int i=0;i<ANGLES;i+=2) {
                    Vec from=origin(s),delta=dirs[i]*4.8,kb=me.knockback*.76,p=from;
                    for(int j=0;j<6;++j) {Vec next=travel(p,delta/6+kb*DT,kb);kb=kb*friction(p);p=next;}
                    double gain=depth(p,obs.radius,obs.tick+8)-depth(path.end,obs.radius,obs.tick+18);
                    double score=8.*gain-5.;
                    if(score>std::max(9.,best.score)) best={score,s,me.pos+dirs[i]*10};
                }
            }
            if(s==SHIELD) continue;''')
Path('work/v7.inc').write_text(d)
