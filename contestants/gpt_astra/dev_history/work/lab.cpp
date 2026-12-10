#include "warlock.hpp"
#include "v7.inc"
#include <fstream>
#include <memory>
using namespace warlock;
using Agent=tactics::Bot;
struct Preset {Build build; Agent::Style style;};
int main() {
    std::ifstream cfg("work/lab-roster.txt");
    std::map<std::string,Preset> roster;
    std::string line;
    while(std::getline(cfg,line)) {
        std::istringstream in(line);std::string key;int a,b,c;Agent::Style s;
        if(in>>key>>a>>b>>c>>s.center>>s.spacing>>s.rune>>s.drive>>s.surprise>>s.late>>s.hunt)
            roster[key]={{a,b,c},s};
    }
    std::map<std::string,Map> maps;
    while(std::getline(std::cin,line)) {
        std::istringstream in(line);std::string map,key;unsigned seed;in>>map>>seed;
        if(!maps.count(map)){std::ifstream file("maps/"+map+".txt");maps[map]=read_map(file);}
        std::vector<Build> builds; std::vector<std::unique_ptr<Agent>> bots;
        while(in>>key) {auto preset=roster.at(key);builds.push_back(preset.build);bots.emplace_back(new Agent);bots.back()->style=preset.style;}
        int n=int(bots.size()); Arena arena(maps[map],int(n>2),n,seed);
        arena.set_builds(builds);
        for(int id=0;id<n;++id){GameInfo g=arena.info();g.seat=id;bots[id]->init(g);}
        while(!arena.finished()){
            arena.begin_tick();std::vector<Action> acts;
            for(int id=0;id<n;++id){auto obs=arena.observe(id);acts.push_back(obs.self().alive?bots[id]->decide(obs):Action{});}
            arena.step(acts);
        }
        std::cout<<line<<" |";
        for(auto& r:arena.results())std::cout<<" "<<r.rank;
        std::cout<<std::endl;
    }
}
