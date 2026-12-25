#include "world_fixture.hpp"
#include "endfilm.hpp"
#include <algorithm>
#include <vector>

using namespace fez;
int main(int argc,char** argv) {
    assert(argc==2);
    load(argv[1]);
    constexpr unsigned max=160*(6+12+3+7)*6;
    std::vector<Vertex> buffer(max+1);
    std::vector<uint32_t> tex(512*256+1);
    FilmMesh film;
    // The movie borrows a 128x64 RGB8 menu texture and the geometry
    // arena. Verify both tails, including the rapid CRT contraction.
    std::vector<uint8_t> rgb(128*64*3+1);
    FilmScreen::wave(rgb.data());
    assert(!rgb.back());
    const auto range=std::minmax_element(rgb.begin(),rgb.end()-1);
    assert(*range.first>=55 && *range.first<=59 && *range.second>=145 && *range.second<=149);
    // Repeating one waveform down every column turns the CRT into rings.
    unsigned varied=0;
    for (unsigned tile=0;tile<128;++tile) {
        unsigned start=tile*64*3;
        if (rgb[start]!=rgb[start+6]) ++varied;
    }
    assert(varied>110);
    static_assert(FilmScreen::vertices<=max);
    for (unsigned frame=0;frame<80;++frame) {
        FilmScreen::grid(buffer.data(),.99f,1,frame*Tick);
        for (unsigned i=0;i<FilmScreen::vertices;++i) {
            const Vertex& v=buffer[i];
            assert(abs(v.x)<=200*64 && abs(v.y)<=120*64 && abs(v.u)<30000 && abs(v.v)<30000);
        }
        assert(!buffer[FilmScreen::vertices].w);
    }
    unsigned still=0,zoom=0,noise=0;
    unsigned cells[32]{},drops[32]{},samples[32]{},ticks=0;
    for (unsigned l:{AreaVillageville3DEnd32,AreaVillageville3DEnd64}) {
        begin(l);
        for (;g.flow.screen==Screen::Play && ticks<24000;++ticks) {
            g.tick({});
            auto& e=g.ending;
            if (e.stage==Finale::LastVillage)
                assert(fabsf(g.pixelsPerUnit()-g.zoom()*(16.f/3))<.001f);
            if (e.film==Finale::Space && e.time<=2) {
                ++still;
                assert(e.radius==1.25f && e.stepTime<.002f);
            }
            if (e.film==Finale::Pixelizer && e.pixelStep>=4) {
                ++zoom;
                assert(e.pixelWidth()==1200/e.pixelStep && e.pixelHeight()==720/e.pixelStep);
                assert(e.pixelWidth()<=300 && e.pixelHeight()<=180 && e.pixelHeight()>0);
            }
            if (ticks%3!=0) continue;
            assert(std::isfinite(g.zoom()) && g.zoom()>0);
            film.prepare(e,buffer.data(),max,tex.data());
            if (e.film==Finale::CubeZoom && e.time<1) {
                assert(film.count>0 && film.count<=2000*6);
                for (unsigned j=0;j<film.count;++j) assert(buffer[j].z==buffer[j/6*6].z);
            }
            if (e.film==Finale::DrumZoom) assert(g.sun.hour>=12 && g.sun.hour<13);
            if (film.noise>0) { assert(!film.count); ++noise; }
            assert(film.count<=max && film.count%3==0);
            assert(!tex.back() && !buffer.back().w && film.pixels<200000);
            auto i=e.film;
            cells[i]=std::max(cells[i],film.count);
            samples[i]=std::max(samples[i],film.pixels);
            drops[i]=std::max(drops[i],film.dropped);
        }
        assert(g.flow.screen==Screen::Credits);
    }
    unsigned peak=0,lost=0;
    for (unsigned i=1;i<=Finale::SwitchOff;++i) {
        if (std::getenv("VERBOSE") || drops[i]) std::printf("%u vertices=%u pixels=%u lost=%u\n",i,cells[i],samples[i],drops[i]);
        peak=std::max(cells[i],peak);
        lost+=drops[i];
    }
    for (unsigned i=Finale::Pixelizer;i<=Finale::JumpUp;++i)
        if (i!=Finale::DrumZoom) assert(cells[i]);
    assert(cells[Finale::Dots] && cells[Finale::Space] && samples[Finale::Space] && samples[Finale::Dots]);
    std::printf("End films: %u ticks, %u peak vertices, %u clipped triangles\n",ticks,peak,lost);
    fflush(stdout);
    assert(!lost && still>=117 && still<=119 && zoom>2700 && noise>300);
}
