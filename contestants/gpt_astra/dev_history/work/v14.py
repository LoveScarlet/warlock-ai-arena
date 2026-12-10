from pathlib import Path
p=Path('work')
d=(p/'v12.inc').read_text()
d=d.replace('    double mineCover=0;', '''    double mineCover=0;
    std::array<double,MAX_PLAYERS> priority{};
    double targetValue(int seat) const {return enemies.size()>1?priority[seat]:1.;}''')
d=d.replace('        for(int e:enemies) anticipate(e);','''        for(int e:enemies) anticipate(e);
        double average=0;
        for(int e:enemies) average+=obs.players[e].hp;
        average/=enemies.size();
        for(int e:enemies) {
            auto& player=obs.players[e];
            Vec next=expected(e,15);
            double margin=depth(next,obs.radius,obs.tick+15);
            double score=1.+clamp((player.hp-average)/120.,-.30,.40);
            if(player.hp<30&&margin<-.8)score*=.58;
            if(length(next-me.pos)<6.5)score+=.13;
            if(margin>2&&length(next)<obs.radius*.44)score+=.10;
            priority[e]=score;
        }''')
d=d.replace('                total+=value;','                total+=value*targetValue(e);')
d=d.replace('score+=weight*value*(1.-.009*(j-5));','score+=weight*value*targetValue(nearest)*(1.-.009*(j-5));')
d=d.replace('value+=f.weight[bucket(burst+4)][k]*chance*reward;','value+=f.weight[bucket(burst+4)][k]*chance*reward*targetValue(e);')
d=d.replace('                    incoming.push_back({src,aim,s,start,.60});','''                    double confidence=.60;
                    if(enemies.size()>1) {
                        double competitor=100;
                        for(int other:enemies) if(other!=id)
                            competitor=std::min(competitor,length(expected(other,0)-src));
                        confidence*=clamp(.65+(competitor-dist)/9.,.15,1.);
                    }
                    incoming.push_back({src,aim,s,start,confidence});''')
# Let edge safety and cast warnings dominate the small encouragement to weave while returning.
d=d.replace('            if(i==ANGLES) style-=.6;', '''            if(i==ANGLES) style-=.6;
            if(!info.map.safe(me.pos,state->radius,state->tick))style*=.22;''')
(p/'v14.inc').write_text(d)
