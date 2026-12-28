#pragma once
#include <stdint.h>

namespace fez::reading {
// Native LCD face for the larger reading setting. The leftmost dot is
// the most significant of "width" bits. Row 0 is the cap line, row 6
// the baseline. Accents and descenders have their own pixels.
struct Letter {
    uint8_t width;
    int8_t top;
    uint16_t row[9];
    int advance() const { return width+2; }
};

inline Letter baseLetter(char16_t c) {
    switch (c) {
    case u' ': return {2,0,{}};
    case u'A':case u'А':return {6,0,{30,33,33,63,33,33,33}};
    case u'B':case u'В':return {6,0,{62,33,33,62,33,33,62}};
    case u'C':case u'С':return {6,0,{31,32,32,32,32,32,31}};
    case u'D':return {6,0,{62,33,33,33,33,33,62}};
    case u'E':case u'Е':return {6,0,{63,32,32,62,32,32,63}};
    case u'F':return {6,0,{63,32,32,62,32,32,32}};
    case u'G':return {6,0,{31,32,32,39,33,33,30}};
    case u'H':case u'Н':return {6,0,{33,33,33,63,33,33,33}};
    case u'I':return {3,0,{7,2,2,2,2,2,7}};
    case u'J':return {5,0,{1,1,1,1,1,17,14}};
    case u'K':case u'К':return {6,0,{33,34,36,56,36,34,33}};
    case u'L':return {5,0,{16,16,16,16,16,16,31}};
    case u'M':case u'М':return {7,0,{65,99,85,73,65,65,65}};
    case u'N':return {6,0,{33,49,41,37,35,33,33}};
    case u'O':case u'О':return {6,0,{30,33,33,33,33,33,30}};
    case u'P':case u'Р':return {6,0,{62,33,33,62,32,32,32}};
    case u'Q':return {6,0,{30,33,33,33,37,34,29}};
    case u'R':return {6,0,{62,33,33,62,36,34,33}};
    case u'S':return {6,0,{31,32,32,30,1,1,62}};
    case u'T':case u'Т':return {7,0,{127,8,8,8,8,8,8}};
    case u'U':return {6,0,{33,33,33,33,33,33,30}};
    case u'V':return {7,0,{65,65,65,34,34,20,8}};
    case u'W':return {7,0,{65,65,65,73,85,99,65}};
    case u'X':case u'Х':return {7,0,{65,34,20,8,20,34,65}};
    case u'Y':return {7,0,{65,34,20,8,8,8,8}};
    case u'Z':return {6,0,{63,1,2,4,8,16,63}};
    case u'Б':return {6,0,{63,32,32,62,33,33,62}};
    case u'Г':return {5,0,{31,16,16,16,16,16,16}};
    case u'Д':return {8,0,{30,34,34,34,34,66,255,129}};
    case u'Ё':return {6,-2,{18,0,63,32,32,62,32,32,63}};
    case u'Ж':return {9,0,{273,146,84,56,84,146,273}};
    case u'З':return {6,0,{62,1,1,30,1,1,62}};
    case u'И':return {6,0,{33,33,35,37,41,49,33}};
    case u'Й':return {6,-2,{30,0,33,33,35,37,41,49,33}};
    case u'Л':return {7,0,{31,33,33,33,33,33,65}};
    case u'П':return {6,0,{63,33,33,33,33,33,33}};
    case u'У':return {6,0,{33,33,33,31,1,1,62}};
    case u'Ф':return {7,0,{8,62,73,73,73,62,8}};
    case u'Ц':return {7,0,{66,66,66,66,66,66,127,1}};
    case u'Ч':return {6,0,{33,33,33,31,1,1,1}};
    case u'Ш':return {7,0,{73,73,73,73,73,73,127}};
    case u'Щ':return {8,0,{146,146,146,146,146,146,255,1}};
    case u'Ъ':return {7,0,{96,32,32,62,33,33,62}};
    case u'Ы':return {7,0,{65,65,65,121,69,69,121}};
    case u'Ь':return {6,0,{32,32,32,62,33,33,62}};
    case u'Э':return {6,0,{62,1,1,31,1,1,62}};
    case u'Ю':return {8,0,{142,145,145,241,145,145,142}};
    case u'Я':return {6,0,{31,33,33,31,9,17,33}};

    case u'a':case u'а':return {5,2,{14,1,15,17,15}};
    case u'b':return {5,0,{16,16,30,17,17,17,30}};
    case u'c':case u'с':return {5,2,{15,16,16,16,15}};
    case u'd':return {5,0,{1,1,15,17,17,17,15}};
    case u'e':case u'е':return {5,2,{14,17,31,16,15}};
    case u'f':return {4,0,{3,4,15,4,4,4,4}};
    case u'g':return {5,2,{15,17,17,17,15,1,30}};
    case u'h':return {5,0,{16,16,30,17,17,17,17}};
    case u'i':return {1,0,{1,0,1,1,1,1,1}};
    case u'j':return {3,0,{1,0,1,1,1,1,1,1,6}};
    case u'k':return {5,0,{16,16,17,18,28,18,17}};
    case u'к':return {5,2,{17,18,28,18,17}};
    case u'l':return {2,0,{2,2,2,2,2,2,1}};
    case u'm':return {7,2,{118,73,73,73,73}};
    case u'n':return {5,2,{30,17,17,17,17}};
    case u'o':case u'о':return {5,2,{14,17,17,17,14}};
    case u'p':case u'р':return {5,2,{30,17,17,17,30,16,16}};
    case u'q':return {5,2,{15,17,17,17,15,1,1}};
    case u'r':return {4,2,{7,8,8,8,8}};
    case u's':return {5,2,{15,16,14,1,30}};
    case u't':return {4,1,{4,15,4,4,4,3}};
    case u'u':return {5,2,{17,17,17,17,15}};
    case u'v':return {5,2,{17,17,17,10,4}};
    case u'w':return {7,2,{65,65,73,85,34}};
    case u'x':case u'х':return {5,2,{17,10,4,10,17}};
    case u'y':case u'у':return {5,2,{17,17,17,17,15,1,30}};
    case u'z':return {5,2,{31,2,4,8,31}};
    case u'б':return {5,0,{7,8,30,17,17,17,14}};
    case u'в':return {5,2,{30,17,30,17,30}};
    case u'г':return {4,2,{15,8,8,8,8}};
    case u'д':return {7,2,{30,18,18,34,127,65}};
    case u'ё':return {5,0,{10,0,14,17,31,16,15}};
    case u'ж':return {7,2,{73,42,28,42,73}};
    case u'з':return {5,2,{30,1,14,1,30}};
    case u'и':return {5,2,{17,19,21,25,17}};
    case u'й':return {5,0,{14,0,17,19,21,25,17}};
    case u'л':return {5,2,{7,9,9,9,17}};
    case u'м':return {5,2,{17,27,21,17,17}};
    case u'н':return {5,2,{17,17,31,17,17}};
    case u'п':return {5,2,{31,17,17,17,17}};
    case u'т':return {5,2,{31,4,4,4,4}};
    case u'ф':return {7,0,{8,8,62,73,73,73,62,8,8}};
    case u'ц':return {6,2,{34,34,34,34,63,1}};
    case u'ч':return {5,2,{17,17,15,1,1}};
    case u'ш':return {7,2,{73,73,73,73,127}};
    case u'щ':return {8,2,{146,146,146,146,255,1}};
    case u'ъ':return {6,2,{48,16,30,17,30}};
    case u'ы':return {6,2,{33,33,57,37,57}};
    case u'ь':return {5,2,{16,16,30,17,30}};
    case u'э':return {5,2,{30,1,15,1,30}};
    case u'ю':return {7,2,{70,73,121,73,70}};
    case u'я':return {5,2,{15,17,15,9,17}};

    case u'0':return {5,0,{14,17,19,21,25,17,14}};
    case u'1':return {3,0,{2,6,2,2,2,2,7}};
    case u'2':return {5,0,{30,1,1,14,16,16,31}};
    case u'3':return {5,0,{30,1,1,14,1,1,30}};
    case u'4':return {5,0,{2,6,10,18,31,2,2}};
    case u'5':return {5,0,{31,16,16,30,1,1,30}};
    case u'6':return {5,0,{14,16,16,30,17,17,14}};
    case u'7':return {5,0,{31,1,2,4,8,8,8}};
    case u'8':return {5,0,{14,17,17,14,17,17,14}};
    case u'9':return {5,0,{14,17,17,15,1,1,14}};
    case u'¡':return {1,0,{1,0,1,1,1,1,1}};
    case u'¿':return {5,0,{4,0,4,8,16,17,14}};
    case u'ß':return {5,0,{14,17,18,22,17,17,22}};
    case u'!':return {1,0,{1,1,1,1,1,0,1}};
    case u',':return {2,5,{1,1,2}};
    case u'.':return {1,6,{1}};
    case u':':return {1,2,{1,0,0,1}};
    case u';':return {2,2,{1,0,0,1,1,2}};
    case u'-':return {4,3,{15}};
    case u'–':case u'—':return {6,3,{63}};
    case u'?':return {5,0,{14,17,1,6,4,0,4}};
    case u'\'':case u'’':return {1,0,{1,1}};
    case u'"':return {3,0,{5,5}};
    case u'(':return {3,0,{1,2,4,4,4,2,1}};
    case u')':return {3,0,{4,2,1,1,1,2,4}};
    case u'…':return {5,6,{21}};
    default:return {};
    }
}

// Add diacritics on the same nine-row grid. A full-size menu glyph here
// would cross the baseline of the next row in subtitles and scrolls.
inline Letter letter(char16_t c) {
    if (c<0xc0 || c>0xff) return baseLetter(c);
    if (c==u'Ç') return {6,0,{31,32,32,32,32,32,31,4,8}};
    if (c==u'ç') return {5,2,{15,16,16,16,15,4,8}};
    struct Accent { const char16_t* chars; const char16_t* plain; uint8_t high,low; };
    static constexpr Accent accents[]={
        {u"ÀÈÌÒÙàèìòù",u"AEIOUaeiou",4,2},
        {u"ÁÉÍÓÚáéíóú",u"AEIOUaeiou",1,2},
        {u"ÂÊÎÔÛâêîôû",u"AEIOUaeiou",2,5},
        {u"ÃÑÕãñõ",u"ANOano",5,10},
        {u"ÄËÏÖÜäëïöü",u"AEIOUaeiou",0,5},
    };
    for (const auto& a:accents) {
        for (int i=0;a.chars[i];++i) if (a.chars[i]==c) {
            Letter glyph=baseLetter(a.plain[i]);
            if (a.plain[i]==u'i') glyph={3,2,{2,2,2,2,2}};
            for (int row=8;row>=2;--row) glyph.row[row]=glyph.row[row-2];
            glyph.top-=2;
            int shift=(glyph.width-3)/2;
            glyph.row[0]=a.high<<shift;
            glyph.row[1]=a.low<<shift;
            return glyph;
        }
    }
    return baseLetter(c);
}
}
