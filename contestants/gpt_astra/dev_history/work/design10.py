from pathlib import Path
p=Path('work')
d=(p/'v9.inc').read_text()
a=d.index('    Vec refuge{};');b=d.index('    int focus=',a)
d=d[:a]+'''    bool allLava=false, ahead=false;
    double mineCover=0;
    Vec screenMine{};
'''+d[b:]
d=d.replace('        double v=terrainScore(p,j);','''        if(allLava) {
            double closest=1e4;
            for(int e:enemies) closest=std::min(closest,length(foePath[e][std::min(j,PATH-1)]-p));
            return ahead?1.8*std::min(21.,closest):-1.15*std::abs(closest-5.5);
        }
        double v=terrainScore(p,j);''')
d=d.replace('        if(!state->runes.empty()) {\n            double missing=', '''        if(mineCover>0) {
            Vec enemy=foePath[focus][std::min(j,PATH-1)];
            double corridor=std::sqrt(nearSegment2(screenMine,p,enemy));
            double dist=length(p-screenMine);
            v+=mineCover*clamp(1.-corridor/3.,0.,1.)*clamp(1.4-dist/7.,0.,1.);
        }
        if(!state->runes.empty()) {
            double missing=''')
d=d.replace('        makeHazards(); Route path;', '''        allLava=obs.radius<=EPS;
        if(!allLava && !info.map.islands.empty() && !obs.bridge_active) {
            allLava=true;
            for(const auto& island:info.map.islands) if(length(island.pos)<=obs.radius+island.radius) allLava=false;
        }
        ahead=true;
        for(int e:enemies) if(obs.players[e].hp+5.>=me.hp) ahead=false;
        mineCover=0;
        for(const auto& m:obs.mines) if(m.owner==me.seat && m.detonate_at<0 && m.expire_tick>obs.tick+18) {
            double score=clamp((11.-length(m.pos-expected(focus,4)))*.50,0.,3.6);
            if(score>mineCover){screenMine=m.pos;mineCover=score;}
        }
        makeHazards(); Route path;''')
d=d.replace('for(int i=0;i<=ANGLES;++i) {\n            Vec d=i==ANGLES?Vec{}:dirs[i];','''int count=state->radius<6.0?ANGLES+1+ANGLES/2:ANGLES+1;
        for(int i=0;i<count;++i) {
            Vec d=i<ANGLES?dirs[i]:i==ANGLES?Vec{}:dirs[(i-ANGLES-1)*2]*.48;''')
(p/'v10.inc').write_text(d)
