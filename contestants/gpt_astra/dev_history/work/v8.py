from pathlib import Path
d=Path('work/v7.inc').read_text()
def rep(a,b):
 global d
 if a not in d:raise RuntimeError(a[:60])
 d=d.replace(a,b)
# Include the actual homing-path estimator from the other experimental branch.
v6=Path('work/v6.inc').read_text()
a=v6.index('    Cast lance()');b=v6.index('    Cast rushCast',a)
i=d.index('    Cast attack(')
d=d[:i]+v6[a:b]+d[i:]
i=d.index('                if(s==ARCANE_LANCE) {');j=d.index('                if(s==SHOCKWAVE||s==RUSH)',i);d=d[:i]+d[j:]
rep('            if(s==SHIELD) continue;', '''            if(s==SHIELD) continue;
            if(s==ARCANE_LANCE) {auto c=lance();if(c.score>best.score) best=c;continue;}''')
rep('        if(focus<0) return {};','''        if(focus<0) return {};
        for(int e:enemies) anticipate(e);''')
i=d.index('    double launchOriginTime')
d=d[:i]+'''    // Blend unobstructed paths with futures in which an already airborne allied shot connects.
    void anticipate(int target) {
        auto& f=mem[target].future;
        const auto& foe=state->players[target];
        for(int k: {0,2,3}) {
            auto& path=f.model[k];
            int earliest=H;Vec impulse{};
            for(auto& b:state->projectiles) {
                if(b.owner!=info.seat || b.knockback<1.0 || b.skill==SWAP ||
                   (b.skill==BOOMERANG&&length(b.velocity)<14.)) continue;
                Vec p=b.pos,v=b.velocity; double left=b.remaining;
                for(int j=0;j<std::min(earliest,19)&&left>EPS;++j) {
                    if(b.skill==ARCANE_LANCE && !b.reflected) {
                        Vec q=path[j];double nearest=norm2(p-q);
                        for(int e:enemies) if(e!=target) {
                            Vec other=mem[e].future.model[k][j];
                            if(norm2(other-p)<nearest){q=other;nearest=norm2(other-p);}
                        }
                        v=normalized(q-p)*8.;
                    }
                    double step=std::min(left,length(v)*DT);if(step<.001) break;
                    Vec direction=normalized(v);
                    double clear=b.skill==MAGMA_ORB?step:rayLength(p,direction,b.radius,step);
                    Vec end=p+direction*clear;
                    double miss=nearSegment2({},path[j]-p,path[j+1]-end);
                    if(miss<sq(BODY_R+b.radius-.05)&&foe.shield_end<=state->tick+j) {
                        earliest=j+1;impulse=direction*(b.knockback*(foe.armor_end>state->tick+j?.5:1.));
                        if(b.skill==HOOK) impulse=normalized(state->self().pos-path[j])*b.knockback;
                        break;
                    }
                    if(clear<step-EPS) break;
                    p=end;left-=step;
                }
            }
            if(earliest>=H) continue;
            Vec pos=path[earliest],last=pos, kb=impulse;
            for(int j=earliest+1;j<=H;++j) {
                Vec original=path[j];double drag=friction(pos);
                Vec voluntary=(original-last)*(norm2(kb)>25?.30:1.);
                pos=travel(pos,voluntary+kb*DT,kb);kb=kb*drag;
                path[j]=pos; last=original;
            }
        }
    }
    Cast meteor(int id) const {
        const auto& me=state->self();const auto& f=mem[id].future;
        const int h=23,seenAt=17;Vec center=expected(id,20);
        if(length(center-me.pos)>22) return {};
        Cast best;
        for(int c=0;c<MODELS+13;++c) {
            Vec aim=center;
            if(c<MODELS) aim=(f.model[c][h]+f.model[c][seenAt])*0.5;
            else if(c<MODELS+8) aim+=dirs[(c-MODELS)*4]*1.25;
            else if(c==MODELS+8) aim=expected(id,seenAt);
            else if(c==MODELS+9) aim=expected(id,h);
            else if(c==MODELS+10 && !state->runes.empty()) aim=state->runes.front().pos;
            else if(c==MODELS+11 && enemies.size()>1) {
                double nearest=1e9;for(int e:enemies)if(e!=id) {
                    Vec p=expected(e,20);if(norm2(p-center)<nearest){nearest=norm2(p-center);aim=(p+center)*.5;}
                }
            } else if(c==MODELS+12) aim=center-normalized(center-home)*1.8;
            aim=me.pos+limit(aim-me.pos,17.);
            double total=0;
            for(int e:enemies) {
                auto& g=mem[e].future;
                if(length(expected(e,20)-aim)>10.) continue;
                double value=0;
                for(int k=0;k<MODELS;++k) {
                    Vec actual=g.model[k][h],warn=g.model[k][seenAt];
                    Vec escape=normalized(warn-aim);
                    if(length(escape)<.1) escape=normalized(actual-aim);
                    Vec drag=state->players[e].knockback*.09;
                    Vec evade=travel(warn,escape*1.45+drag,drag);
                    for(int branch=0;branch<2;++branch) {
                        double react=state->players[e].slow_end>state->tick+seenAt?.25:.58;
                        Vec p=branch?evade:actual;
                        double dist=length(p-aim);
                        double chance=clamp((3.28-dist)/.72,0.,1.);
                        if(chance<=0) continue;
                        double fall=1.-.35*std::min(1.,dist/2.5);
                        double push=pushValue(p,normalized(p-aim),46.*fall);
                        value+=g.weight[2][k]*(branch?react:1.-react)*chance*
                               (40.*fall+push+6.);
                    }
                }
                if(state->players[e].armor_end>state->tick+h) value*=.6;
                if(e==focus&&enemies.size()>1)value*=1.06;
                total+=value;
            }
            Vec future=me.pos+chosenMove*3.8+me.knockback*.24;
            if(length(future-aim)<3.6)total-=me.hp<18?42.:7.;
            if(state->tick<6)total*=.33;
            if(total>best.score)best={total,METEOR,aim};
        }
        return best;
    }
'''+d[i:]
rep('    Cast attack(int skill,int id) const {','''    Cast attack(int skill,int id) const {
        if(skill==METEOR) return meteor(id);''')
rep('                auto c=attack(s,e);','''                auto c=attack(s,e);
                if(s!=METEOR && SKILLS[s].knockback>0) {
                    for(auto& w:obs.warnings) if(w.owner==me.seat && w.skill==METEOR) {
                        int until=w.fire_tick-obs.tick;
                        double hitTime=SKILLS[s].windup+length(expected(e,6)-me.pos)/(std::max(1.,SKILLS[s].speed)*DT);
                        if(hitTime+1<until&&length(expected(e,until)-w.pos)<2.5) c.score*=.43;
                    }
                }''')
# Replace the gain baseline with a short, physically possible post-blink trajectory.
i=d.index('                for(int i=0;i<ANGLES;i+=2) {\n                    Vec target=me.pos+dirs[i]*SKILLS[s].range;')
j=d.index('                continue;\n            }',i)
d=d[:i]+'''                Vec castPos=origin(s);double range=SKILLS[s].range;
                for(int i=0;i<ANGLES+int(obs.runes.size());++i) {
                    Vec target=i<ANGLES?me.pos+dirs[i]*range:obs.runes[0].pos;
                    target=me.pos+limit(target-me.pos,range);
                    Vec land=physics::blink_landing(info.map,castPos,target,range);
                    if(length(land-me.pos)<.85) continue;
                    Vec kb=me.knockback*.36,slide=land;
                    double postDanger=0, minDepth=100;
                    for(int j=1;j<13;++j) {
                        Vec old=slide;
                        double drag=friction(slide);
                        slide=travel(slide,(kb+normalized(home-slide)*(norm2(kb)>25?1.5:3.))*DT,kb);
                        kb=kb*drag;
                        postDanger=std::max(postDanger,hazardCost(old,slide,j,me.armor_end>obs.tick+j));
                        minDepth=std::min(minDepth,depth(slide,obs.radius,obs.tick+j));
                        for(auto& w:obs.warnings) if(w.skill==METEOR&&w.fire_tick==obs.tick+j&&length(slide-w.pos)<2.9)
                            postDanger=std::max(postDanger,w.owner==me.seat?14.:50.);
                    }
                    double gain=positional(slide,12)-positional(path.end,18);
                    double badLanding=std::max(0.,-.2-minDepth);
                    double rescue=std::max(0.,-depth(path.end,obs.radius,obs.tick+20))-
                                  std::max(0.,-depth(slide,obs.radius,obs.tick+13));
                    double value=gain*2.+(path.danger-postDanger)*.92+rescue*3.8-15.-badLanding*2.;
                    if(!obs.runes.empty()&&length(land-obs.runes[0].pos)<1.31&&length(me.pos-obs.runes[0].pos)>1.65)
                        value+=15.+std::min(25.,MAX_HP-me.hp);
                    if(value>std::max(7.,best.score)) best={value,s,target};
                }
'''+d[j:]
Path('work/v8.inc').write_text(d)
