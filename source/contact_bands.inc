#pragma once

// Included after Platform, inside namespace fez. The collider list is sorted
// horizontally. Tall levels can still put over 1,300 candidates under one
// foot. Skip whole runs whose vertical bounds miss the question, preserving
// every pointer, tie and neighbour in the original order.
struct ContactBands {
    struct Extent { float bottom,top; };
    static constexpr unsigned Stride=8,Limit=17408;
    const Platform* base=nullptr;
    unsigned count=0;
    Extent extents[Limit/Stride];

    void select(const Platform* platforms,unsigned size);
    void expand(unsigned i,const Platform& p) {
        auto& e=extents[i/Stride];
        // Scripted lifts change Y without re-sorting the projection.
        if (p.motion) { e={-INFINITY,INFINITY};return; }
        if (p.y>e.top) e.top=p.y;
        if (p.bottom()<e.bottom) e.bottom=p.bottom();
    }

    struct Range {
        const Platform* first;
        const Platform* last;
        const Extent* ext;
        unsigned head;
        float low,high;

        struct Cursor {
            const Platform* p;
            const Platform* next;
            const Extent* ext;
            const Range* range;

            void seek(unsigned advance) {
                while (p<range->last) {
                    const auto& e=*ext++;
                    unsigned left=unsigned(range->last-p);
                    next=p+(advance<left ? advance : left);
                    if (e.top>=range->low && e.bottom<=range->high) break;
                    p=next;
                    advance=Stride;
                }
            }
            const Platform& operator*() const { return *p; }
            bool operator!=(const Platform* end) const { return p!=end; }
            void operator++() {
                if (++p==next && p!=range->last) seek(Stride);
            }
        };
        Cursor begin() const {
            Cursor it{first,last,ext,this};
            if (ext) it.seek(head);
            return it;
        }
        const Platform* end() const { return last; }
    };
};
