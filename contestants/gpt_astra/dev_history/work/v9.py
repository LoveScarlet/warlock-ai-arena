from pathlib import Path
b=Path('work')
d=(b/'v8.inc').read_text()
s=d.index('    Cast attack(')
d=d[:s]+'''    Cast mine() const {
        const auto& me=state->self();
        for(auto& m:state->mines) if(m.owner==me.seat && m.detonate_at>=0) return {};
        std::vector<Vec> candidates;
        auto place=[&](Vec p) {
            Vec point=me.pos+limit(p-me.pos,SKILLS[FIRE_MINE].range);
            if(!info.map.open(point,0)) return;
            for(Vec q:candidates) if(norm2(q-point)<.16) return;
            candidates.push_back(point);
        };
        for(int e:enemies) {
            Vec mid=expected(e,18);
            if(length(expected(e,5)-me.pos)>17.) continue;
            Vec inward=normalized(home-mid);
            for(int h:{12,19,28}) {
                Vec p=expected(e,h);
                place(p+inward*1.0);place(p);place(p+inward*2.0);
            }
            place(mid+perp(inward)*1.5);place(mid-perp(inward)*1.5);
            for(int k=0;k<MODELS;++k) place(mem[e].future.model[k][19]+inward);
        }
        if(!state->runes.empty()) place(state->runes[0].pos);
        place(me.pos);place(home);place(me.pos+chosenMove*3.1);
        Cast best;
        for(Vec p:candidates) {
            double value=0;
            for(int k=0;k<MODELS;++k) {
                int trigger=H;
                for(int e:enemies) {
                    const auto& path=mem[e].future.model[k];
                    for(int j=12;j<=std::min(31,trigger);j+=2) {
                        if(nearSegment2(p,path[j],path[j+2])<sq(1.75)) {trigger=j;break;}
                    }
                }
                if(trigger==H) continue;
                int burst=std::min(H,trigger+8);
                for(int e:enemies) {
                    const auto& f=mem[e].future;
                    Vec ep=f.model[k][burst];
                    double chance=clamp((3.16-length(ep-p))/.76,0.,1.);
                    if(chance<=0) continue;
                    Vec dir=normalized(ep-p);
                    double reward=16.+pushValue(ep,dir,32);
                    if(state->players[e].armor_end>state->tick+burst) reward*=.56;
                    value+=f.weight[bucket(burst+4)][k]*chance*reward;
                }
            }
            double reserve=0.;
            if(!state->runes.empty() && length(p-state->runes[0].pos)<1.6) reserve+=5.0;
            if(depth(p,state->radius,state->tick+40)>.1) {
                reserve+=2.*clamp(1.-length(p-home)/9.,0.,1.);
                for(int e:enemies) {
                    Vec enemy=expected(e,4);
                    double shield=nearSegment2(p,me.pos,enemy);
                    reserve+=clamp((3.-std::sqrt(shield))*.50,0.,1.25);
                }
            }
            for(auto& m:state->mines) if(m.owner==me.seat&&norm2(p-m.pos)<sq(2.5)) reserve-=4.;
            value=.92*value+reserve;
            if(value>best.score) best={value,FIRE_MINE,p};
        }
        return best;
    }
'''+d[s:]
d=d.replace('            if(s==ARCANE_LANCE) {auto c=lance();','            if(s==FIRE_MINE){auto c=mine();if(c.score>best.score)best=c;continue;}\n            if(s==ARCANE_LANCE) {auto c=lance();')
(b/'v9.inc').write_text(d)
