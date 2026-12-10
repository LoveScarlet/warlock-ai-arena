from pathlib import Path
d=Path('work/v5.inc').read_text()
def rep(a,b):
 global d
 if a not in d:raise RuntimeError(a[:70])
 d=d.replace(a,b)
rep('} runeNav, foeNav, homeNav;', '''} runeNav, foeNav, homeNav, strategicNav;
    Vec strategicPoint{};
    int strategicTick=-100, strategicCount=-1;
    double strategicWeight=0, runeWeight=1;
    void strategy() {
        const auto& me=state->self();
        bool multi=enemies.size()>1;
        int tick=state->tick;
        if(!multi) {strategicWeight=0;return;}
        strategicWeight=1.60;
        if(tick-strategicTick<16&&strategicCount==int(enemies.size())) return;
        strategicCount=int(enemies.size());strategicTick=tick;
        double r=std::max(.01,state->radius-shrink*34);
        Vec best=me.pos;double high=-1e30;
        auto consider=[&](Vec p) {
            if(!info.map.open(p,BODY_R+.05)) return;
            double depthHere=depth(p,r,tick+30);
            double value=-.34*length(p-home)-.58*length(p-me.pos)-1.6*std::max(0.,4.0-depthHere)
                         -8.*std::max(0.,.65-depthHere)-.12*length(p-strategicPoint);
            double worst=0,total=0,offence=0;
            for(int e:enemies) {
                Vec rival=expected(e,9),away=p-rival;
                double dist=length(away);
                double nearest=1e5;
                for(int other:enemies) if(other!=e) nearest=std::min(nearest,length(rival-expected(other,8)));
                double attention=clamp(.52+(nearest-dist)/8.,.10,1.);
                Vec dir=normalized(away);
                double line=rayLength(rival,dir,.20,dist);
                double expos=line+.4>=dist?1.:has(e,MAGMA_ORB)?.62:.28;
                double reach=has(e,MAGMA_ORB)?16.:12.;
                double wall=rayLength(p,dir,BODY_R,reach);
                double landing=depth(p+dir*wall,r,tick+33);
                double lava=clamp(1.2-landing,0.,15.);
                double local=attention*expos*(clamp((17.-dist)/8.,0.,1.)*(5.+lava*1.32)
                                               +1.1*std::max(0.,7.-dist));
                worst=std::max(worst,local);total+=local;
                double hurt=clamp((85.-state->players[e].hp)/75.,0.,1.);
                offence=std::max(offence,(.20+.8*hurt)*std::max(0.,8.-std::abs(dist-6.5)));
            }
            value-=.84*worst+.34*total;
            value+=offence;
            if(!state->runes.empty()) value-=.57*runeWeight*std::min(23.,length(p-state->runes[0].pos));
            if(value>high){high=value;best=p;}
        };
        consider(home);consider(me.pos);consider(strategicPoint);
        for(int i=0;i<ANGLES;i+=2) {
            for(double scale:{.15,.32,.51,.70,.86}) consider(dirs[i]*(r*scale));
            for(double len:{2.,5.5,9.}) consider(me.pos+dirs[i]*len);
        }
        strategicPoint=best;
        nav(strategicNav,strategicPoint,0,16);
    }''')
rep('            v-=std::min(30.,dist)*(.85+', '            v-=runeWeight*std::min(30.,dist)*(.85+')
rep('        if(bladeNeed>.01) {','''        if(strategicWeight>0) v-=strategicWeight*strategicNav.distance(p);
        if(bladeNeed>.01) {''')
rep('        makeHazards(); Route path;', '''        runeWeight=1.;
        if(!obs.runes.empty()) {
            Vec r=obs.runes.front().pos;
            double own=runeNav.distance(me.pos);
            double contest=1e3;
            for(int e:enemies) {
                double gap=length(expected(e,4)-r);
                Vec motion=expected(e,10)-expected(e,0);
                if(dot(normalized(motion),normalized(r-expected(e,0)))<.25) gap+=3.5;
                contest=std::min(contest,gap);
            }
            runeWeight=clamp(1.10+(contest-own)*.085,.25,1.35);
        }
        strategy();
        makeHazards(); Route path;''')
a=d.index('    Cast rushCast(')
d=d[:a]+'''    Cast lance() const {
        const auto& me=state->self();
        const auto& f=mem[focus].future;
        Vec launch=origin(ARCANE_LANCE);
        double score=0.;
        for(int k=0;k<MODELS;++k) {
            Vec p=launch;
            double weight=f.weight[1][k];
            for(int j=5;j<35;++j) {
                int nearest=-1;double near=1e10;
                for(int id:enemies) {
                    double dist=norm2(mem[id].future.model[k][j]-p);
                    if(dist<near){near=dist;nearest=id;}
                }
                if(nearest<0) break;
                Vec q=mem[nearest].future.model[k][j],next=mem[nearest].future.model[k][j+1];
                Vec dir=normalized(q-p);
                double step=rayLength(p,dir,SKILLS[ARCANE_LANCE].radius,8*DT);
                Vec end=p+dir*step;
                if(nearSegment2({},q-p,next-end)<sq(.74)) {
                    double value=22.+pushValue(next,dir,28)+4.3;
                    if(state->players[nearest].shield_end>state->tick+j) value*=.08;
                    else if(has(nearest,SHIELD)&&j>9) value*=.81;
                    score+=weight*value*(1.-.009*(j-5));
                    break;
                }
                if(step<8*DT-EPS) break;
                p=end;
            }
        }
        return {score,ARCANE_LANCE,me.pos+normalized(expected(focus,5)-me.pos)*12.};
    }
'''+d[a:]
rep('            if(s==SHIELD) continue;\n            for(int e:enemies)', '''            if(s==SHIELD) continue;
            if(s==ARCANE_LANCE){auto a=lance();if(a.score>best.score)best=a;continue;}
            for(int e:enemies)''')
i=d.index('                if(s==ARCANE_LANCE) {');j=d.index('                if(s==SHOCKWAVE||s==RUSH)',i);d=d[:i]+d[j:]
# Do not lure the defender off an island just to gain a few meters of attack range.
rep('runeWeight=1.;\n        if(!obs.runes.empty())','''if(info.map.bridge_until>obs.tick && std::abs(me.pos.y)<info.map.bridge_width+.4
            && std::abs(me.pos.x)<info.map.bridge_length+2.) returnUrgency*=.25;
        runeWeight=1.;
        if(!obs.runes.empty())''')
Path('work/v6.inc').write_text(d)
