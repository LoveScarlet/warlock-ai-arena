#include "warlock.hpp"
#include "mix7.hpp"
#include "mix8.hpp"
#include "mix9.hpp"
#include "mix10.hpp"
#include <memory>
#include <fstream>
using namespace warlock;
struct Driver {
    virtual ~Driver()=default;
    virtual void init(const GameInfo& g)=0;
    virtual Action decide(const Obs& o)=0;
};
template<class Agent> struct Controller:Driver {
    Agent bot;
    Controller(const std::array<double,7>& s) {
        bot.style={s[0],s[1],s[2],s[3],s[4],s[5],s[6]};
    }
    void init(const GameInfo& g) override {bot.init(g);}
    Action decide(const Obs& o) override {return bot.decide(o);}
};
struct Profile {int v;Build build;std::array<double,7> style;};
int main() {
    std::map<std::string,Profile> profiles;std::string line,key;
    std::ifstream file("work/mixed-profiles.txt");
    while(std::getline(file,line)){
        std::istringstream in(line);Profile pf;int a,b,c;
        in>>key>>pf.v>>a>>b>>c;pf.build={a,b,c};for(auto& x:pf.style)in>>x;
        profiles[key]=pf;
    }
    std::map<std::string,Map> maps;
    while(std::getline(std::cin,line)){
        std::istringstream in(line);std::string map;unsigned seed;in>>map>>seed;
        if(!maps.count(map)){std::ifstream f(map+".txt");maps[map]=read_map(f);}
        std::vector<std::unique_ptr<Driver>> agents;std::vector<Build> builds;
        while(in>>key) {
            auto& v=profiles.at(key);builds.push_back(v.build);
            if(v.v==7)agents.emplace_back(new Controller<mix7::Bot>(v.style));
            else if(v.v==8)agents.emplace_back(new Controller<mix8::Bot>(v.style));
            else if(v.v==9)agents.emplace_back(new Controller<mix9::Bot>(v.style));
            else agents.emplace_back(new Controller<mix10::Bot>(v.style));
        }
        int n=agents.size();Arena arena(maps[map],n>2,n,seed);arena.set_builds(builds);
        for(int i=0;i<n;++i){GameInfo g=arena.info();g.seat=i;agents[i]->init(g);}
        while(!arena.finished()){
            arena.begin_tick();std::vector<Action> acts;
            for(int i=0;i<n;++i){auto o=arena.observe(i);acts.push_back(o.self().alive?agents[i]->decide(o):Action{});}
            arena.step(acts);
        }
        std::cout<<line<<" |";for(auto& r:arena.results())std::cout<<" "<<r.rank;
        std::cout<<std::endl;
    }
}