from pathlib import Path
d=Path('work/v4.inc').read_text()
def rep(a,b):
 global d
 if a not in d:raise RuntimeError(a[:60])
 d=d.replace(a,b)
rep('constexpr int MODELS = 6;', 'constexpr int MODELS = 8;')
rep('    std::array<Vec,64> positions{};', '''    std::array<Vec,64> positions{};
    struct Example {Vec v,old,axis; double range=0,margin=0; bool rune=false;};
    std::array<Example,256> examples{};''')
rep('    double crowdScale=1, returnUrgency=0;', '''    double crowdScale=1, returnUrgency=0;
    struct ReturnBlade {int id=-1,stamp=-100; Vec line{},source{}; bool fixed=false;};
    ReturnBlade blade;
    std::array<double,MAX_PLAYERS> attention{};
    std::array<int,MAX_PLAYERS> attentionTick{};
    double bladeNeed=0;''')
rep('        std::array<double,MODELS> prior{.29,.16,.18,.17,.10,.10};','''        Vec axis=normalized(state->self().pos-e.pos);
        auto into=[&](Vec v,Vec a){return Vec{dot(v,a),dot(v,perp(a))};};
        Memory::Example x{input,older,axis,length(state->self().pos-e.pos),depth(e.pos,state->radius,state->tick),!state->runes.empty()};
        m.examples[t%256]=x;
        int similar=-1; double nearest=1e20;
        Vec local=into(input,axis),oldLocal=into(older,axis);
        for(int past=std::max(0,t-247);past+H+DELAY<t;past+=2) {
            auto& ex=m.examples[past%256];
            double diff=.62*norm2(local-into(ex.v,ex.axis))+.16*norm2(oldLocal-into(ex.old,ex.axis))
                          +.11*sq(x.range-ex.range)+.11*sq(x.margin-ex.margin)
                          +(x.rune!=ex.rune?4.:0.)+.002*(t-past);
            if(diff<nearest){nearest=diff;similar=past;}
        }
        std::array<double,MODELS> prior{.25,.12,.16,.09,.07,.08,.13,.10};''')
rep('                if(k==5) v=Vec{};', '''                if(k==5) v=Vec{};
                if(k==6 && similar>=0 && nearest<15) {
                    auto& ex=m.examples[similar%256];
                    Vec next=into(m.examples[(similar+j)%256].v,ex.axis);
                    v=axis*next.x+perp(axis)*next.y;
                }
                if(k==7) {
                    Vec a=normalized(state->self().pos-pos);
                    v=a*local.x+perp(a)*local.y;
                    if(depth(pos,state->radius,state->tick+j)<.7) v=normalized(home-pos)*RUN_V;
                }''')
rep('        for(const auto& b:state->projectiles) {\n            if(info.teams[b.owner]==me.team) continue;', '''        bladeNeed=0;
        for(const auto& b:state->projectiles) {
            if(b.owner==me.seat && b.skill==BOOMERANG) {
                if(b.id!=blade.id){blade={};blade.id=b.id;}
                double speed=length(b.velocity);
                if(speed>14) blade.line=normalized(b.velocity)*-1.;
                if(speed<.2){blade.fixed=true;blade.source=b.pos;blade.stamp=tick;}
                if(blade.fixed&&speed<14) {
                    if(speed>1.){blade.source=b.pos;blade.line=normalized(b.velocity);blade.stamp=tick;}
                    if(me.cd_end[BOOMERANG]>tick+12) bladeNeed=clamp((me.cd_end[BOOMERANG]-tick-10)/48.,0.,1.);
                }
            }
            if(info.teams[b.owner]==me.team) continue;''')
rep('                    const double factors[]={.75,0.,1.15,.38};','''                    double meError=length((p-src)-dir*clamp(dot(p-src,dir),0.,b.remaining+3));
                    double otherError=30.;
                    for(int oid:enemies) if(oid!=b.owner) {
                        Vec op=expected(oid,0)-src;
                        otherError=std::min(otherError,length(op-dir*clamp(dot(op,dir),0.,b.remaining+3)));
                    }
                    double targetMe=clamp(.5+(otherError-meError)*.18,0.,1.);
                    attention[b.owner]=.40*attention[b.owner]+.60*targetMe;
                    attentionTick[b.owner]=tick;
                    const double factors[]={.75,0.,1.15,.38};''')
rep('v-=close*(enemies.size()>1?1.65*crowdScale:1.35);','''double gaze=clamp(1.-(state->tick-attentionTick[e])/75.,0.,1.);
            double pressure=1.+(attention[e]-.50)*gaze*.8;
            v-=close*(enemies.size()>1?1.55*crowdScale*pressure:1.35);''')
rep('        if(huntTarget>=0 && meleeConfidence>0) {','''        if(bladeNeed>.01) {
            double along=dot(p-blade.source,blade.line);
            if(along>=-.4&&along<14.2) {
                double time=std::max(0.,j-(state->tick==blade.stamp?2.:0.))*DT;
                double dist=length(p-(blade.source+blade.line*(10.5*time)));
                v+=bladeNeed*2.5*clamp(1.4-dist*.28,0.,1.4);
            }
        }
        if(huntTarget>=0 && meleeConfidence>0) {''')
rep('        if(ready(RUSH)) best=rushCast(path);','''        if(ready(RUSH)) {
            best=rushCast(path);
            for(int e:enemies) {
                Vec target=expected(e,6), dir=normalized(target-me.pos);
                double distance=length(target-me.pos);
                if(distance>5.5||distance<.2) continue;
                double clear=rayLength(me.pos,dir,BODY_R,std::max(.01,distance-.90));
                if(clear+.94<distance) continue;
                double v=17.+pushValue(target,dir,36.);
                if(obs.players[e].shield_end>obs.tick+5) v*=.63;
                if(v>best.score) best={v,RUSH,me.pos+dir*10.};
            }
        }''')
rep('                if(value>best.score) best={value,s,from};','''                for(const auto& b:obs.projectiles) if(b.owner!=me.seat && b.power>0 && b.skill!=SWAP) {
                    const int dt=obs.tick+2-b.sample_tick;
                    Vec loc=b.pos+b.velocity*(DT*dt);
                    if(norm2(loc-from)>sq(3.05+b.radius)||b.remaining<length(b.velocity)*DT*dt) continue;
                    double danger=physics::contact(loc-from,b.velocity-me.velocity,b.radius+.5,.23);
                    if(danger<INF && path.danger>5)
                        value+=std::min(2.,double(b.power))/b.power*(b.damage+.8*b.knockback)*.84;
                }
                if(value>best.score) best={value,s,from};''')
rep('double duel=clamp(1.0-(next-obs.tick-7)/75.,.28,1.);','''double duel=clamp(1.0-(next-obs.tick-7)/80.,.20,1.);''')
rep('meleeConfidence=.33*duel;\n                rangePref[huntTarget]=2.4+3.8*(1.-duel);', '''meleeConfidence=.12*duel;
                rangePref[huntTarget]=2.+1.7*(1.-duel);''')
rep('double escape=std::max(0.,safety)*2.6+std::min(26.,path.danger*.65);','''double escape=std::max(0.,safety)*1.85+std::min(14.,path.danger*.43);''')
rep('        if(me.cast==DRAIN){act.move={};return act;}', '''        if(me.cast==DRAIN){act.move={};return act;}''')
Path('work/v5.inc').write_text(d)
