import sys
from pathlib import Path
src=Path('work')/(sys.argv[1]+'.inc')
def rep(old,new):
 global data
 if old not in data:raise RuntimeError(old)
 data=data.replace(old,new)
data=src.read_text()
rep('Vec go=-1.0==0?Vec{}:normalized(home-pos);','Vec go=normalized(home-pos);')
rep('Vec previous{}, home{}, chosenMove{};', '''Vec previous{}, home{}, chosenMove{};
    std::array<Vec,64> myPos{},myVel{};
    std::array<int,MAX_PLAYERS> castSince{}, lastCastSample{};
    std::array<double,MAX_PLAYERS> rangePref{};
    std::array<std::array<Vec,PATH>,MAX_PLAYERS> foePath{};
    std::array<std::array<double,4>,MAX_PLAYERS> leadError{};
    std::map<int,int> seen;
    struct Incoming {Vec start,aim; int skill,age; double confidence;};
    std::vector<Incoming> incoming;
    double safestDepth=0;''')
rep('        int tick=state->tick;\n        const auto& me=state->self();\n        for(const auto& b:state->projectiles)', '''        int tick=state->tick;
        const auto& me=state->self();
        for(int id:enemies) {
            const auto& e=state->players[id];
            if(e.cast<0) lastCastSample[id]=-1;
            else if(lastCastSample[id]<0||e.sample_tick==0) {
                castSince[id]=e.sample_tick;lastCastSample[id]=e.sample_tick;
                int start=e.sample_tick;
                Vec src=e.pos;
                int modelTick=std::max(0,start-DELAY);
                Vec p=myPos[modelTick%64],v=myVel[modelTick%64];
                double dist=length(src-p);
                // A new hostile windup is visible before its projectile. Consider likely locked angles.
                for(int s:info.builds[id]) {
                    if((!SKILLS[s].power&&s!=LIGHTNING&&s!=RUSH)||mem[id].next[s]>start+2||s==ARCANE_LANCE) continue;
                    double lead=.05*(DELAY+SKILLS[s].windup)+(s==LIGHTNING?.30:dist/std::max(1.,SKILLS[s].speed));
                    int model=0;
                    for(int k=1;k<4;++k) if(leadError[id][k]<leadError[id][model]) model=k;
                    double factor=(model==0?.75:model==1?0.:model==2?1.15:.38);
                    Vec aim=normalized(p+limit(v*lead*factor,7.)-src);
                    incoming.push_back({src,aim,s,start,.60});
                }
            }
        }
        incoming.erase(std::remove_if(incoming.begin(),incoming.end(),[&](const Incoming& a){return tick-a.age>20;}),incoming.end());
        for(const auto& a:incoming) {
            const auto& s=SKILLS[a.skill];
            int age=tick-a.age-s.windup;
            if(age>=DELAY+1&&a.skill!=LIGHTNING&&a.skill!=RUSH) continue;
            double ray=s.range;
            if(a.skill!=MAGMA_ORB) ray=rayLength(a.start,a.aim,s.radius,s.range);
            for(int j=0;j<PATH;++j) {
                int time=age+j;
                if(a.skill==LIGHTNING) {
                    if(time==6) hazards[j].push_back({a.start,a.start+a.aim*ray,.92,19,-1});
                    continue;
                }
                double d=time*DT*s.speed;
                if(time<0||d>ray) continue;
                double end=std::min(ray,d+s.speed*DT);
                hazards[j].push_back({a.start+a.aim*d,a.start+a.aim*end,s.radius+.57,(s.damage+.65*s.knockback)*a.confidence,-1});
            }
        }
        for(const auto& b:state->projectiles)''')
rep('cd=std::max(cd,b.sample_tick-1-age-SKILLS[b.skill].windup+SKILLS[b.skill].cooldown);','''int start=b.sample_tick-1-age-SKILLS[b.skill].windup;
                cd=std::max(cd,start+SKILLS[b.skill].cooldown);
                if(!seen.count(b.id)&&age<=2&&start>=0&&b.skill!=ARCANE_LANCE) {
                    seen.emplace(b.id,start);
                    Vec dir=normalized(b.velocity),src=b.pos-dir*SKILLS[b.skill].speed*DT*(age+1);
                    int old=std::max(0,start-DELAY);
                    Vec p=myPos[old%64],v=myVel[old%64];
                    double d=length(p-src);
                    double lead=(DELAY+SKILLS[b.skill].windup)*DT+d/SKILLS[b.skill].speed;
                    const double factors[]={.75,0.,1.15,.38};
                    for(int k=0;k<4;++k) {
                        Vec offset=p+limit(v*(lead*factors[k]),7.)-src;
                        double miss=length(offset-dir*dot(offset,dir));
                        leadError[b.owner][k]=.84*leadError[b.owner][k]+.16*std::min(5.,miss);
                    }
                }''')
rep('-.21*length(p-home);','''-.45*length(p-home) - .34*length(p)
               - .75*std::max(0.,std::min(8.,r*.60)-d);''')
a=data.index('            Vec ep=mem[e].future.model[0]')
b=data.index('            if(q.hp<25',a)
data=data[:a]+'''            Vec ep=foePath[e][std::min(j,PATH-1)];
            double dist=length(ep-p);
            double safeRange=rangePref[e];
            double close=std::max(0.,safeRange-dist);
            v-=close*(enemies.size()>1?2.7:1.55);
            if(e==focus && enemies.size()==1) v-=1.24*std::max(0.,dist-safeRange-2.6);
            Vec attackDir=normalized(p-ep);
            if(dist<18.5) {
                double push=has(e,MAGMA_ORB)?15.5:11.6;
                if(has(e,SHOCKWAVE)&&dist<4.8) push=17;
                Vec dest=p+attackDir*push;
                double impact=rayLength(p,attackDir,BODY_R,push);
                if(impact<push) dest=p+attackDir*impact;
                double landing=depth(dest,state->radius,state->tick+18);
                v-=.95*std::min(10.,std::max(0.,.5-landing))*clamp((20-dist)/10,.35,1.);
                if(enemies.size()>1) {
                    double nearby=1e6;
                    for(int other:enemies) if(other!=e) nearby=std::min(nearby,length(foePath[other][std::min(j,PATH-1)]-ep));
                    v-=.65*std::max(0.,std::min(nearby+1.,15.)-dist);
                }
            }
'''+data[b:]
rep('v-=std::min(30.,dist)*(.94+std::min(30.,missing)*.042);','''v-=std::min(30.,dist)*(1.55+std::min(30.,missing)*.055);''')
rep('int phase=(state->tick+info.seat*23)/31;', '''int phase=(state->tick+info.seat*23)/15;''')
rep('style+=.65*std::abs(dot(perp(toward),d));','''style+=1.0*std::abs(dot(perp(toward),d));
            int old=std::max(0,state->tick-DELAY-3);
            Vec p=myPos[old%64], v=myVel[old%64];
            Vec extrap=p+limit(v*.70,4.5);
            double surprise=length(r.end-extrap);
            style+=.55*std::min(surprise,6.);''')
rep('makeHazards(); Route path;', '''myPos[obs.tick%64]=me.pos; myVel[obs.tick%64]=me.velocity;
        for(int e:enemies) {
            for(int j=0;j<PATH;++j) foePath[e][j]=expected(e,j);
            rangePref[e]=has(me.seat,SHOCKWAVE)||has(me.seat,RUSH)?2.0:has(me.seat,ARCANE_LANCE)?6.3:12.2;
            if(enemies.size()>1) rangePref[e]=std::max(11.5,rangePref[e])+1.;
        }
        makeHazards(); Route path;''')
rep('if(s==SHOCKWAVE||s==RUSH) {','''if(s==ARCANE_LANCE) {
                    Vec p=expected(e,6),dir=normalized(p-me.pos);
                    double d=length(me.pos-p);
                    if(d>12.8) continue;
                    double clear=rayLength(origin(s),dir,SKILLS[s].radius,d);
                    double v=(20.+pushValue(p,dir,28))*clamp((13-d)/7,.04,.98);
                    if(clear+.15<d) v*=.10;
                    if(v>best.score) best={v,s,p};
                    continue;
                }
                if(s==SHOCKWAVE||s==RUSH) {''')
src.write_text(data)
