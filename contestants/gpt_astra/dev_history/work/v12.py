from pathlib import Path
p=Path('work')
d=(p/'v10.inc').read_text()
d=d.replace('        relativeSpace=clamp(','''        style=enemies.size()>1 ? Style{.78,1.23,.77,.72,1.5,1.8,1.55} : Style{};
        relativeSpace=clamp(''')
d=d.replace('if(s==FIRE_MINE){auto c=mine();','if(s==FIRE_MINE&&enemies.size()>1){auto c=mine();')
d=d.replace('Vec kb,int start=0) const {','Vec kb,int windup=0) const {')
d=d.replace('if(me.cast>=0&&me.cast!=FIRE_BARRAGE&&tick+j<me.cast_end) speed=std::min(speed,2.5);','if((j<windup || (me.cast>=0&&me.cast!=FIRE_BARRAGE&&tick+j<me.cast_end)) && norm2(kb)<=25.) speed*=.5;')
d=d.replace('if(j>=start&&me.shield_end<=tick+j)', 'if(me.shield_end<=tick+j)')
d=d.replace('        if(best.score>5) {act.skill=best.skill;act.target=best.at;if(best.skill==DRAIN) act.move={};}', '''        if(best.score>5) {
            int windup=SKILLS[best.skill].windup;
            Route castRoute=route(chosenMove,me.pos,me.knockback,windup);
            Vec castMove=chosenMove;
            if(castRoute.danger>path.danger+8) {
                for(int i=0;i<ANGLES;i+=2) {
                    if(dot(dirs[i],chosenMove)<-.1) continue;
                    auto alt=route(dirs[i],me.pos,me.knockback,windup);
                    if(alt.score>castRoute.score){castMove=dirs[i];castRoute=alt;}
                }
            }
            if(castRoute.danger-path.danger<.64*best.score+10.) {
                act.move=castMove;previous=castMove;act.skill=best.skill;act.target=best.at;
            }
        }''')
a=d.index('    Cast mine()')
d=d[:a]+'''    Cast intercept(double danger) const {
        if(danger<13. || !ready(FIREBALL))return {};
        Vec from=origin(FIREBALL);
        Cast best;
        for(const auto& b:state->projectiles) {
            if(b.owner==info.seat || b.skill==SWAP || b.power<1 || length(b.velocity)<3.) continue;
            Vec pos=b.pos;double left=b.remaining;
            int age=state->tick-b.sample_tick;
            for(int j=-age;j<16 && left>0.;++j) {
                Vec dir=normalized(b.velocity);
                if(b.skill==ARCANE_LANCE&&!b.reflected) dir=normalized(state->self().pos+chosenMove*(std::max(j,0)*DT*5)-pos);
                double step=std::min(left,length(b.velocity)*DT);
                if(b.skill!=MAGMA_ORB && rayLength(pos,dir,b.radius,step)<step-EPS) break;
                Vec end=pos+dir*step;
                if(j>=3) {
                    Vec aim=normalized((end+pos)*.5-from);
                    Vec shot=from+aim*((j-3)*23*DT), next=shot+aim*(23*DT);
                    if(nearSegment2({},pos-shot,end-next)<sq(.36+b.radius-.03) &&
                       rayLength(from,aim,.36,length(next-from))+.36>=length(shot-from)) {
                        double save=std::min(1.,2./b.power)*std::min(danger,b.damage+.72*b.knockback);
                        if(save>best.score)best={save,FIREBALL,state->self().pos+aim*20};
                        break;
                    }
                }
                pos=end;left-=step;
            }
        }
        return best;
    }
'''+d[a:]
d=d.replace('        Cast best;\n        for(int s:loadout)', '        Cast best=intercept(path.danger);\n        for(int s:loadout)')
(p/'v12.inc').write_text(d)
