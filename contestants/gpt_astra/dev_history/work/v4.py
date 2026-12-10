from pathlib import Path
d=Path('work/v3.inc').read_text()
def rep(a,b):
 global d
 if a not in d:raise RuntimeError(a[:100])
 d=d.replace(a,b)
rep('} runeNav, foeNav;', '} runeNav, foeNav, homeNav;')
rep('double meleeConfidence=0, availableDepth=0;', '''double meleeConfidence=0, availableDepth=0;
    double crowdScale=1, returnUrgency=0;
    Vec lastSafe{};''')
rep('        return -2.15*std::max(0.,2.8-d)-4.1*std::max(0.,.25-d)','''        return -3.25*std::max(0.,std::min(3.4,availableDepth)-d)-8.1*std::max(0.,std::min(.75,availableDepth)-d)''')
rep('-.45*length(p-home) - .34*length(p)', '''-.52*length(p-home) - .43*length(p) - returnUrgency*homeNav.distance(p)''')
rep('v-=close*(enemies.size()>1?2.7:1.55);','''v-=close*(enemies.size()>1?1.65*crowdScale:1.35);''')
rep('v-=.95*std::min(10.,','v-=(enemies.size()>1?.55:.9)*std::min(10.,')
rep('v-=.65*std::max(0.,std::min(nearby+1.,15.)-dist);','v-=.52*crowdScale*std::max(0.,std::min(nearby+1.,15.)-dist);')
rep('v-=std::min(30.,dist)*(1.55+std::min(30.,missing)*.055);','''double bonus=clamp((depth(state->runes[0].pos,state->radius,state->tick+25)+.4)/2.,.35,1.);
            v-=std::min(30.,dist)*(.85+std::min(30.,missing)*.064)*bonus;''')
rep('        if(melee) {','''        availableDepth=std::max(0.,depth(home,obs.radius,obs.tick+16));
        double currentDepth=depth(me.pos,obs.radius,obs.tick+15);
        crowdScale=clamp((obs.radius-3.)/12.,.06,1.);
        returnUrgency=clamp((4.7-currentDepth)*.68,0.,3.4);
        if(returnUrgency>.01) nav(homeNav,home,0,42);
        if(melee) {''')
rep('double duel=clamp(1.0-(next-obs.tick-7)/44.,0.,1.);','''double duel=clamp(1.0-(next-obs.tick-7)/75.,.28,1.);''')
rep('meleeConfidence=duel;\n                rangePref[huntTarget]=10.8-9.3*duel;','''meleeConfidence=.33*duel;
                rangePref[huntTarget]=2.4+3.8*(1.-duel);''')
rep('meleeConfidence=duel*clamp(.48+finish*.63-risk*.55-(near-8.)*.045,0.,1.);','''meleeConfidence=duel*clamp(.37+finish*.65-risk*.43-(near-8.)*.05+(1.-crowdScale)*.95,0.,1.);''')
rep('13.-11.*meleeConfidence:14.', '12.-10.*meleeConfidence:12.')
rep('            double value=hit+escape+approach+clamp(progress*.95,-10.,16.)-6.-crossed','''            double value=hit+escape+approach+clamp(progress*.63,-7.,9.)-8.-crossed''')
rep('            if(hit<6 && safety<1 && approach<6 && path.danger<10) value-=13.;','''            if(hit<9 && approach<6 && depth(me.pos,state->radius,state->tick+7)>0) value-=17.;
            if(hit<6 && safety<2.4 && approach<6) value-=13.;''')
rep('int phase=(state->tick+info.seat*23)/15;', '''int phase=(state->tick+info.seat*23)/13;''')
rep('if(i==ANGLES) style-=.6;', '''if(i==ANGLES) style-=.6;
            if(depth(me.pos,state->radius,state->tick+10)<.2) style*=.15;''')
Path('work/v4.inc').write_text(d)
