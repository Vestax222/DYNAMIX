#ifndef RK0
#define RK0 600
#define RK28 2400
#endif
#ifndef FK1
#define FK1 18
#define FK2 0
#define FK3 0
#define FK4 0
#endif
#ifndef DRV3MAX
#define DRV3MAX 64
#endif
#ifndef DRV3WET
#define DRV3WET 128
#endif
#include "build_r6e_card.h"
#include "dsp.hpp"
__attribute__((used)) static const unsigned*const dxNeedsHold=&op1f_hold_1; // a base older than 33 says so in the log
// Diagnostic switches (all 1 = normal engine). Used only by the crackle-hunt test packs.
#ifndef DIAG_A
#define DIAG_A 1
#endif
#ifndef DIAG_D
#define DIAG_D 1
#endif
#ifndef DIAG_HALF
#define DIAG_HALF 1
#endif
#ifndef DIAG_PK
#define DIAG_PK 1
#endif
#ifndef DIAG_RAMP
#define DIAG_RAMP 1
#endif
using namespace binghi;
extern "C" const Op1fCard op1f_card_dynamix OP1F_NAMED("op1f_card_dynamix");

namespace {
constexpr unsigned slots = 8;
unsigned groups[slots][5], monoStamp[slots][KitSize];
using KitEdits = unsigned short[KitSize][ControlCount];
volatile KitEdits padEdits[slots][2];
volatile unsigned kitBank[slots];
volatile unsigned groupNo[slots];
// CUSTOM kit (group 28): every key points at any sound of the factory kits (kit 0..27, pad 0..23); saved with the sound.
constexpr unsigned customGroup=28,groupTotal=40,listTotal=34; // EXTRA (26) is not listed; saved sounds that use it still load
// groups 29..36: melodic kits (one Nord bank C sound on all 24 keys, chromatic); group 28 stays CUSTOM so saved sounds keep their kit
static inline bool isCustom(unsigned g){return g==customGroup;}
static inline bool isMelodicKit(unsigned g){return g==27||(g>customGroup&&g<37);} // 37..40 are drum kits
static inline bool isMonoKit(unsigned g){return g==27||g==35||g==36;}
// List: 21 factory kits, ROOTS, SYGNAL, KIT A, BASS, 8 melodic, EMPTY. Unlisted groups still load from saved sounds.
static constexpr unsigned char listOrder[listTotal]={38,37,39,27,6,29,33,24,21,7,36,12,10,9,11,34,19,32,3,17,20,30,14,16,31,22,23,35,5,18,13,15,8,28};
static inline unsigned kitAt(unsigned i){return listOrder[i];}
static inline unsigned kitPos(unsigned g){for(unsigned i=0;i<listTotal;i++)if(listOrder[i]==g)return i;return 0;}
volatile unsigned char srcG[slots][24],srcP[slots][24];
constexpr unsigned emptySrc=31; // a CUSTOM key with nothing on it: silent
// KIT page (was SOUND): FROM kit (browseG, keys play its sounds), GRABBED sound (heldG/heldP, 255 = none), and which keyboard the keys act on
volatile unsigned char browseG[slots],heldG[slots],heldP[slots];
// Kit name: 8 characters, each 0..37 = ' ', A-Z, 0-9, '-'. Default "CUSTOM 1".
constexpr unsigned nameLen=8,nameSet=38;
volatile unsigned char kitName[slots][nameLen];
volatile unsigned nameCursor[slots];
static void defaultName(unsigned slot){static constexpr unsigned char d[nameLen]={5,13,16,20,25,0,28,0};for(unsigned i=0;i<nameLen;i++)kitName[slot][i]=d[i];nameCursor[slot]=6;}
static char nameChar(unsigned c){return c==0?' ':c<=26?char('A'+c-1):c<=36?char('0'+c-27):'-';}
[[maybe_unused]] static void nameText(unsigned slot,char*out){for(unsigned i=0;i<nameLen;i++)out[i]=nameChar(kitName[slot][i]);unsigned n=nameLen;while(n&&out[n-1]==' ')--n;out[n]=0;}
volatile bool focusTo[slots];
volatile unsigned fromPad[slots];

static constexpr unsigned short mixRows[3][24]={ // groups 37..39: ASTA, ROOTS, SYGNAL; each key is one bank row
 {840,846,841,847,49,103,842,848,104,44,56,843,849,599,844,32,845,28,39,597,596,116,118,115},
 {0,30,31,19,43,10,4,21,2,18,140,34,6,23,7,50,11,9,15,12,13,14,16,17},
 {24,18,25,850,27,37,67,40,26,42,41,45,46,62,66,23,52,61,57,58,59,69,70,71},
};
static unsigned rowOf(unsigned g,unsigned p){return g==26?600+p:g==27?624+p:g>=37?unsigned(mixRows[g-37][p]):g>customGroup?648+(g-29)*24+p:nordPanelIndex(g>=13,g%13+1,p);}
static unsigned panelRow(unsigned slot,unsigned pad){
 unsigned g=groupNo[slot];
 return isCustom(g)?(srcG[slot][pad]==emptySrc?rowOf(0,pad):rowOf(srcG[slot][pad],srcP[slot][pad])):rowOf(g,pad);
}

static unsigned kitFor(unsigned slot){
 unsigned g=groupNo[slot];
 return g<13 ? FirstBankAGroupKit+g : FirstBankBGroupKit+g-13;
}
static constexpr const char* dxNames[]={"A01-04","A05-08","A09-12","JAM","A17-20","RESO","BOOT","CUTOF","WOOSH","EARIE","DOUBLES","EIGHT-O","DO IT","SYNCOPE","LASER","WONKY","LAUNCH","KARIB","SUBSET","FOGGY","KCGH","CURRENT","MISTER-Y","MOUTH","CHIRRP","B47-50","EXTRA","BASS","EMPTY","CALIMBA","KOTO","MARIMBA","GLASS","CHIME","FM","PERC","DETUNED","ASTA","A ROOTS","B-SYGNAL"};
volatile unsigned editVersion[slots];
unsigned keptVersion[slots];
bool pendingLoad[slots];
volatile unsigned lastPad[slots], lastVelocity[slots];
static bool picking[slots];
static int cursor320[slots],fraction327[slots];
volatile unsigned shownSlot, shownFlags;
volatile unsigned bank[slots];
volatile bool editAll[slots];
volatile unsigned char fixedVelocity[slots][KitSize];
// Drum kits, PITCH with EDIT ALL: how far each pad has been turned past an end, so that turning back puts the
// intervals back. pitchMark is the value that turn wrote; a pad that no longer holds it has been changed since.
static short pitchOver[slots][KitSize];
static unsigned short pitchMark[slots][KitSize];
static inline void forgetPitchOver(unsigned slot){for(unsigned k=0;k<KitSize;k++)pitchOver[slot][k]=0;}
constexpr unsigned pageCount = 5;
constexpr unsigned srcPage = 4;
static inline bool browsing(unsigned slot){return bank[slot]==srcPage&&isCustom(groupNo[slot])&&!focusTo[slot];}
constexpr unsigned mixPage = 3;
constexpr unsigned formerSettingsPage = 4;
constexpr unsigned clickBlue = 54;
constexpr unsigned redEncoder = 3;
constexpr unsigned clickRed = 54 + redEncoder;
constexpr unsigned clickWhite = clickRed - 1;
constexpr int pageLabelX[] = {79,145,247,315};
constexpr const char* pageNames[] = {"TONE", "BEND+NOISE", "CLICK", "MIX/EQ/DIST", "KIT"};
struct FieldControl { int id; const char* name; int maximum; };
// Each column is a single encoder. Shift selects the lower faceplate label.
constexpr FieldControl pages[pageCount][2][4] = {
    {{{NotePitch,"PITCH",255},{NordWave,"WAVE",35},{ToneFreq,"FREQ",50},{Decay,"DECAY",50}},
     {{Pan,"PAN",18},{Spectra,"SPECTRA",99},{ToneDyn,"DYN FILTER",9},{ToneCurve,"MODE",6}}},
    {{{BendAmount,"TONE BEND",BendPanelLast},{NoiseDecay,"NOISE DECAY",50},{Cutoff,"NOISE FREQ",50},{Resonance,"NOISE RESO",20}},
     {{BendTime,"TIME",50},{NoiseCurve,"MODE",5},{NoiseDyn,"DYN FILTER",18},{NoiseFilter,"FILT TYPE",7}}},
    {{{Transient,"CLICK LVL",50},{Level,"KEY LEVEL",100},{Attack,"KEY ATTACK",50},{Retrigger,"RETRIG",7}},
     {{ClickType,"CLICK TYPE",11},{Group,"MONO GROUP",4},{ReleaseTime,"KEY DECAY",50},{RepeatRate,"RETRIG RATE",8}}},
    {{{NoiseLevel,"NOISE LVL",50},{EqGain,"EQ GAIN",18},{Drive,"DIST",50},{-1,"KEY VEL LOCK",127}},
     {{ToneLevel,"TONE LVL",50},{EqFrequency,"EQ FREQ",50},{DriveType,"TYPE",3},{-1,"EDIT ALL KEYS",1}}},
    {{{-1,"SOURCE KIT",0},{-1,"SOURCE PAD",0},{-1,"",0},{-1,"",0}},
     {{-1,"",0},{-1,"",0},{-1,"",0},{-1,"",0}}},
};

const FieldControl& encoderControl(unsigned page, unsigned knob, bool shift) {
    return pages[page][shift && (pages[page][1][knob].id >= 0 || (page==mixPage && knob==redEncoder))][knob];
}

constexpr int waveOrder[]={0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,35,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34};
constexpr int rateOrder[]={8,0,1,2,3,4,5,6,7};
constexpr int noiseFilterOrder[] = {0, 1, 4, 2, 5, 3, 6, 7};

bool isChoice(int control) {
    return control == NordWave || control == ClickType || control == NoiseFilter ||
        control == ToneCurve || control == NoiseCurve || control == DriveType ||
        control == Group || control == Retrigger || control == RepeatRate;
}

int fieldValue(const FieldControl& control, int raw) {
    switch (control.id) {
    case NordWave: for(int j=1;j<=35;j++)if(waveOrder[j]==raw)return j;return 1;
    case RepeatRate: for(int j=0;j<=8;j++)if(rateOrder[j]==raw)return j;return 1;
    case ClickType: return raw ? limit(raw - 2,0,11) : -1;
    case Spectra: return (raw*100)>>7;
    case Level: return signedQuotient(raw * 50 + 63,127);
    case NotePitch: return (raw & 127) * 2 + ((raw >> 7) & 1);
    case BendAmount:
        if (raw >= BendPanelBase) return raw - BendPanelBase;
        if (bendUnits(raw) <= 0) return limit(BendPanelZero + bendUnits(raw),0,BendPanelZero);
        return BendPanelNumeric + limit(bendUnits(raw),0,50);
    case NoiseDyn: return signedQuotient(raw * 18 + 63,127);
    case ToneDyn: return signedQuotient(raw * 9 + 63,127);
    case NoiseFilter:
        for (int i = 0; i <= 7; ++i) if (raw == noiseFilterOrder[i]) return i;
        return 0;
    default: break;
    }
    return isChoice(control.id) ? raw : signedQuotient(raw * control.maximum + 63, 127);
}

int storedFieldValue(const FieldControl& control, int position) {
    switch (control.id) {
    case NordWave: return waveOrder[position];
    case RepeatRate: return rateOrder[position];
    case ClickType: return position + 2;
    case Spectra: return (position*128+99)/100;
    case Level: return signedQuotient(position * 127 + 25,50);
    case NotePitch: return position ? (position >> 1) + ((position & 1) << 7) : ExplicitPitchZero;
    case BendAmount: return BendPanelBase + position;
    case NoiseDyn: return signedQuotient(position * 127 + 9,18);
    case ToneDyn: return signedQuotient(position * 127 + 8,9);
    case NoiseFilter: return noiseFilterOrder[position];
    default: break;
    }
    return isChoice(control.id) ? position
        : signedQuotient(position * 127 + control.maximum / 2, control.maximum);
}

const char* choiceLabel(int control, int value) {
    constexpr const char* clicks[] = {"NOISE 1","NOISE 2","NOISE 3","PULSE 1","PULSE 2","PULSE 3","HP PULSE 1","HP PULSE 2","HP PULSE 3","CHIRP1","CHIRP2","CHIRP3"};
    constexpr const char* filters[] = {"OFF","LOW 12","LOW 24","BAND 6","BAND 12","HIGH 12","HIGH 24","HI CUT"};
    constexpr const char* toneModes[] = {"EXP 1","LINEAR","EXP 2","EXP 3","GATE","FAST","PUNCH","DYN"};
    constexpr const char* noiseModes[] = {"BLEND","LINEAR","EXP 1","EXP 2","EXP 3","GATE","DYN"};
    constexpr const char* distortions[] = {"OFF","DRUM","SAMPLE","RING"};
    constexpr const char* repeats[] = {"1/4","1/8","1/16","1/32","1/64","1/8T","1/16T","1/32T","SWING 1/8"};
    switch (control) {
    case BendAmount: {
        constexpr const char* fineBend[] = {
            "RISE 9","RISE 8","RISE 7","RISE 6","RISE 5","RISE 4","RISE 3","RISE 2","RISE 1","OFF","FALL 1","FALL 2","FALL 3","FALL 4","FALL 5","FALL 6","FALL 7","FALL 8","FALL 9"
        };
        return value < BendPanelNumeric ? fineBend[value] : value==BendPanelNumeric?"OFF":nullptr;
    }
    case NordWave: return waveOrder[value]==35?"HARMONIC 7":waveNames[waveOrder[value]];
    case ClickType: return clicks[value];
    case NoiseFilter: return filters[value];
    case ToneCurve: return toneModes[value];
    case NoiseCurve: return noiseModes[value];
    case DriveType: return distortions[value];
    case RepeatRate: return repeats[value];
    case Retrigger: return value ? nullptr : "OFF";
    default: return nullptr;
    }
}
bool pageReady;
constexpr char kitKey[] = "dynamix_panel_kit";
constexpr char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
constexpr unsigned legacyKitBytes = 3 + KitSize * (ControlCount + 1);
constexpr unsigned kitBytes = legacyKitBytes + 1;
constexpr unsigned kitChars = (kitBytes * 8 + 5) / 6;
static_assert(kitChars + 2 <= OP1F_VALUE_MOST, "BINGHI kit fits in one kept value");
constexpr unsigned oldUserKitBytes = kitBytes + 30; // V400-V403 custom kits: 24 keys x (5 bit kit + 5 bit pad)
constexpr unsigned oldUserKitChars = (oldUserKitBytes * 8 + 5) / 6;
constexpr unsigned userKitBytes = oldUserKitBytes + 6; // + the kit name: 8 characters of 6 bits
constexpr unsigned userKitChars = (userKitBytes * 8 + 5) / 6;
static_assert(userKitChars + 2 <= OP1F_VALUE_MOST, "custom kit fits in one kept value");
char kitText[userKitChars + 3];
unsigned char kitBytesBuffer[userKitBytes];

int maxSetting(unsigned control) {
    switch (control) {
    case Group: return 4;
    case Algorithm: return 127;
    case NoiseFilter: return 7;
    case ClickType: return 13;
    case BendAmount: return BendPanelBase + BendPanelLast;
    case NoiseCurve: return 6;
    case ToneCurve: return 7;
    case ToneWave: return 4;
    case NordWave: return 35;
    case NotePitch: return ExplicitPitchZero;
    case DriveType: return 3;
    case MeasuredProfile: return 0;
    case PlayMode: return 2;
    case Retrigger: return 7;
    case RepeatRate: return 8;
    case MonoPad: return 1;
    default: return 127;
    }
}

void encodeKit(unsigned slot) {
    const bool user = isCustom(groupNo[slot]);
    const unsigned total = user ? userKitBytes : kitBytes;
    kitBytesBuffer[0] = user ? 5 : 3;
    kitBytesBuffer[kitBytes-1]=groupNo[slot];
    if(user){
        unsigned bits=0,acc=0,at=kitBytes;
        for(unsigned i=0;i<24;i++){
            acc=(acc<<10)|(unsigned(srcG[slot][i])<<5)|srcP[slot][i];bits+=10;
            while(bits>=8){bits-=8;kitBytesBuffer[at++]=static_cast<unsigned char>(acc>>bits);}
        }
        bits=0;acc=0; // the name, 8 x 6 bits, right after the sources
        for(unsigned i=0;i<nameLen;i++){
            acc=(acc<<6)|kitName[slot][i];bits+=6;
            while(bits>=8){bits-=8;kitBytesBuffer[at++]=static_cast<unsigned char>(acc>>bits);}
        }
    }
    for(unsigned i=0;i<24;i++)kitBytesBuffer[kitBytes-25+i]=fixedVelocity[slot][i];
    kitBytesBuffer[1] = static_cast<unsigned char>(bank[slot] | (editAll[slot] ? 128u : 0u));
    kitBytesBuffer[2] = static_cast<unsigned char>(lastPad[slot]);
    const auto& edits = padEdits[slot][kitBank[slot]];
    unsigned at = 3;
    for (unsigned pad = 0; pad < KitSize; ++pad) {
        for (unsigned control = 0; control < ControlCount; ++control) {
            if(control==MeasuredProfile)continue;
            const unsigned val = edits[pad][control];
            kitBytesBuffer[at++] = static_cast<unsigned char>(val);
            if (control == MeasuredProfile || control == NotePitch)
                kitBytesBuffer[at++] = static_cast<unsigned char>(val >> 8);
        }
    }
    unsigned bits = 0, acc = 0, out = 0;
    kitText[out++] = '"';
    for (unsigned i = 0; i < total; ++i) {
        acc = (acc << 8) | kitBytesBuffer[i];
        bits += 8;
        while (bits >= 6) {
            bits -= 6;
            kitText[out++] = digits[(acc >> bits) & 63u];
        }
    }
    if (bits) kitText[out++] = digits[(acc << (6 - bits)) & 63u];
    kitText[out++] = '"';
    kitText[out] = 0;
}

int decodeDigit(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    return c == '+' ? 62 : c == '/' ? 63 : -1;
}

bool decodeKit(unsigned slot, int size) {
    constexpr int legacyKitChars = (legacyKitBytes * 8 + 5) / 6;
    if ((size != kitChars + 2 && size != legacyKitChars + 2 && size != int(userKitChars) + 2 && size != int(oldUserKitChars) + 2) ||
        kitText[0] != '"' || kitText[size - 1] != '"') return false;
    unsigned bits = 0, acc = 0, out = 0;
    for (int i = 1; i < size - 1; ++i) {
        const int digit = decodeDigit(kitText[i]);
        if (digit < 0) return false;
        acc = (acc << 6) | static_cast<unsigned>(digit);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            kitBytesBuffer[out++] = static_cast<unsigned char>(acc >> bits);
        }
    }
    const bool named = kitBytesBuffer[0] == 5;
    const bool user = kitBytesBuffer[0] == 4 || named;
    const bool extended = kitBytesBuffer[0] == 3 || user;
    if (out != (named ? userKitBytes : user ? oldUserKitBytes : extended ? kitBytes : legacyKitBytes) ||
        (!extended && kitBytesBuffer[0] != 1) || (kitBytesBuffer[1] & 127) > formerSettingsPage || kitBytesBuffer[2] >= KitSize)
        return false;
    unsigned at = 3;
    const unsigned back = kitBank[slot] ^ 1u;
    for (unsigned pad = 0; pad < KitSize; ++pad) {
        for (unsigned control = 0; control < ControlCount; ++control) {
            if(control==MeasuredProfile){padEdits[slot][back][pad][control]=0;continue;} unsigned val = kitBytesBuffer[at++];
            if (control == MeasuredProfile || (extended && control == NotePitch))
                val |= static_cast<unsigned>(kitBytesBuffer[at++]) << 8;
            if (!extended && control == NotePitch && val > 128) return false;
            if (val > 1u + static_cast<unsigned>(maxSetting(control))) return false;
            padEdits[slot][back][pad][control] = static_cast<unsigned short>(val);
        }
    }
    if(!extended || kitBytesBuffer[kitBytes-1]>=groupTotal || isCustom(kitBytesBuffer[kitBytes-1])!=user)return false;
    unsigned sg[24],sp[24];
    if(user){
        unsigned bits=0,acc=0,at=kitBytes;
        for(unsigned i=0;i<24;i++){
            while(bits<10){acc=(acc<<8)|kitBytesBuffer[at++];bits+=8;}
            bits-=10;
            const unsigned v=(acc>>bits)&1023u;
            sg[i]=v>>5;sp[i]=v&31;
            if((sg[i]>=28&&sg[i]!=emptySrc)||sp[i]>=24)return false;
        }
    }
    for(unsigned i=0;i<24;i++)if(kitBytesBuffer[kitBytes-25+i]>127)return false;
    for(unsigned i=0;i<24;i++)fixedVelocity[slot][i]=kitBytesBuffer[kitBytes-25+i];
    if(user)for(unsigned i=0;i<24;i++){srcG[slot][i]=sg[i];srcP[slot][i]=sp[i];}
    if(user){
        defaultName(slot);
        if(named){
            unsigned nb=0,na=0,nat=oldUserKitBytes;
            for(unsigned i=0;i<nameLen;i++){
                while(nb<6){na=(na<<8)|kitBytesBuffer[nat++];nb+=8;}
                nb-=6;const unsigned c=(na>>nb)&63u;
                kitName[slot][i]=static_cast<unsigned char>(c<nameSet?c:0);
            }
        }
    }
    groupNo[slot]=kitBytesBuffer[kitBytes-1];
    lastPad[slot] = kitBytesBuffer[2];
    const unsigned savedPage = kitBytesBuffer[1] & 127;
    bank[slot] = savedPage == formerSettingsPage && !user ? mixPage : savedPage;
    editAll[slot] = (kitBytesBuffer[1] & 128) != 0;
    if(isMelodicKit(groupNo[slot])){ // melodic kits always open with edit-all on; mono kits put unset keys on group 1
        editAll[slot]=true;
        if(isMonoKit(groupNo[slot]))for(unsigned key=0;key<24;key++)if(!padEdits[slot][back][key][Group])padEdits[slot][back][key][Group]=2;
    }
    __asm__ __volatile__("" ::: "memory");
    kitBank[slot] = back;
    return true;
}

void serviceStorage() {
    for (unsigned slot = 0; slot < slots; ++slot) {
        if (pendingLoad[slot]) {
            pendingLoad[slot] = false;
            heldG[slot] = 255; focusTo[slot] = false; // nothing is held on the KIT page after a sound is loaded
            forgetPitchOver(slot);
            const int size = op1f_value_get(&op1f_card_dynamix, OP1F_KEEP_DRUM, slot, kitKey, kitText, sizeof(kitText));
            if (!decodeKit(slot, size)) {
                const unsigned back = kitBank[slot] ^ 1u;
                for (unsigned pad = 0; pad < KitSize; ++pad)
                    for (unsigned control = 0; control < ControlCount; ++control)
                        padEdits[slot][back][pad][control] = 0;
                groupNo[slot]=listOrder[0];
                for(unsigned i=0;i<24;i++)fixedVelocity[slot][i]=0;
                lastPad[slot] = 0;
                bank[slot] = 0;
                editAll[slot] = false;
                kitBank[slot] = back;
            }
            keptVersion[slot] = editVersion[slot];
            continue;
        }
        const unsigned current = editVersion[slot];
        if (current == keptVersion[slot]) continue;
        encodeKit(slot);
        if (op1f_value_set(&op1f_card_dynamix, OP1F_KEEP_DRUM, slot, kitKey, kitText) == 0)
            keptVersion[slot] = current;
    }
}

int value(unsigned slot, unsigned pad, unsigned control) {
    const unsigned stored = padEdits[slot][kitBank[slot]][pad][control];
    if (control == MeasuredProfile) return 0;
    return stored ? static_cast<int>(stored - 1) : nordPanelValue(panelRow(slot,pad),control);
}

constexpr int toneModeOrder[] = {0,2,3,1,6,4,5};
constexpr int noiseModeOrder[] = {0,2,3,4,1,5};

int decayModeCount(bool tone) {
    return tone ? sizeof(toneModeOrder)/sizeof(toneModeOrder[0])
                : sizeof(noiseModeOrder)/sizeof(noiseModeOrder[0]);
}

int decayModePosition(unsigned slot, unsigned pad, int control) {
    const bool tone = control == ToneCurve;
    const int mode = value(slot,pad,control);
    const int soft = value(slot,pad,tone ? ToneSoft : NoiseSoft);
    const int count = decayModeCount(tone);
    if (mode == (tone ? 7 : 6))
        return count + signedQuotient(soft * 50 + 63,127);
    const int* order = tone ? toneModeOrder : noiseModeOrder;
    for (int i = 0; i < count; ++i) if (mode == order[i]) return i;
    return 0;
}

unsigned profilePitch(unsigned){return 0;}


int pitchPosition(unsigned slot, unsigned pad) {
    const int raw = value(slot,pad,NotePitch);
    if (melodicKit(kitFor(slot)))
        return limit(((raw & 127) + static_cast<int>(pad)) * 2 + ((raw >> 7) & 1),0,255);
    if(raw==ExplicitPitchZero)return 0;
    if (raw) return (raw & 127) * 2 + ((raw >> 7) & 1);
    const unsigned profile = value(slot,pad,MeasuredProfile);
    if (value(slot,pad,NordWave)) return 0;
    const unsigned root = profilePitch(profile);
    if (!root) return profile ? 114 : 0;
    unsigned low = 0, high = 255;
    while (low < high) {
        const unsigned mid = (low + high) / 2;
        if (notePitchStep((mid >> 1) + ((mid & 1) << 7)) < root) low = mid + 1;
        else high = mid;
    }
    const auto step = [](unsigned halfNote) { return notePitchStep((halfNote >> 1) + ((halfNote & 1) << 7)); };
    if (low && root < step(low) && step(low) - root > root - step(low - 1)) --low;
    return low;
}

bool usesFittedVoice(unsigned slot, unsigned pad) {
    return value(slot,pad,MeasuredProfile) && !value(slot,pad,NordWave);
}

int toneFrequencyPosition(unsigned slot, unsigned pad, const FieldControl& control) {
    const int raw = value(slot,pad,control.id);
    // Older fitted patches store zero for an open filter.
    return usesFittedVoice(slot,pad) && !raw ? control.maximum : fieldValue(control,raw);
}

int panelValue(unsigned slot, unsigned pad, const FieldControl& control) {
    if (control.id == ToneFreq) return toneFrequencyPosition(slot,pad,control);
    if (control.id == Transient && value(slot,pad,ClickType) < 2) return 0;
    return fieldValue(control,value(slot,pad,control.id));
}

bool controlAvailable(unsigned slot, unsigned pad, int control) {
    switch (control) {
    case Spectra: {
        const int wave = value(slot,pad,NordWave);
        return wave != 1 && wave != 7; // A1 and t1 have no Spectra parameter.
    }
    case ToneFreq:
    case ToneDyn:
        return value(slot,pad,NordWave) != 1;
    default:
        return control >= 0;
    }
}

// A fitted half-life is separate from the editable decay knob.
static inline int fittedHalfLife(unsigned,unsigned,bool){return 0;}


// The page changes far less often than it is shown. The paint calls of a frame are recorded first; if the base held
// this buffer's picture and the calls are the same as the ones drawn into it, nothing is drawn. Same pixels, less work.
struct DxOp{const unsigned char*cover;unsigned colour;short x,y,w,h,stride,pad;};
static constexpr unsigned dxOpMax=900;
static DxOp dxOps[dxOpMax];
static unsigned dxOpCount=0,dxSpilled=0;
static void*dxTarget=nullptr;
static void dxPut(const DxOp&o){
    if(o.cover)op1f_paint_mask(dxTarget,o.x,o.y,o.w,o.h,o.cover,o.stride,o.colour);
    else op1f_paint_box(dxTarget,o.x,o.y,o.w,o.h,o.colour);
}
static void dxRecord(void*canvas,int x,int y,int w,int h,const unsigned char*cover,int stride,unsigned colour){
    dxTarget=canvas;
    const DxOp o={cover,colour,short(x),short(y),short(w),short(h),short(stride),0};
    if(dxOpCount==dxOpMax){for(unsigned i=0;i<dxOpCount;i++)dxPut(dxOps[i]);dxOpCount=0;dxSpilled=1;} // too many to hold: draw this frame whole
    dxOps[dxOpCount++]=o;
}
static void dxBox(void*c,int x,int y,int w,int h,unsigned colour){dxRecord(c,x,y,w,h,nullptr,0,colour);}
static void dxCover(void*c,int x,int y,int w,int h,const unsigned char*cover,int stride,unsigned colour){dxRecord(c,x,y,w,h,cover,stride,colour);}

#include "dxfont.inc"
#include "dxfontL.inc"
static bool dxBig=false; // the four parameter pages draw with the larger glyphs
// Rounded text (Quicksand, SIL OFL 1.1): glyph coverage masks drawn with op1f_paint_mask. Cap height 7 px, as the
// built-in 5x7 font. Returns the text's pixel width like op1f_paint_text. Regenerate dxfont.inc to change size.
static int dxTextWidth(const char* text){
    int width=0;
    for(;*text;++text)if(*text>=32&&*text<127)width+=(dxBig?dxGlyphsLarge:dxGlyphs)[*text-32].adv;
    return width;
}
static bool dxCell=false; // when set, x is the left edge of a 96 px column cell and the text is centred in it
static int dxText(void* canvas,int x,int y,const char* text,unsigned colour,int){
    if(dxCell)x+=(96-dxTextWidth(text))/2;
    int pen=x;
    for(;*text;++text){
        if(*text<32||*text>=127)continue;
        const DxGlyph& g=(dxBig?dxGlyphsLarge:dxGlyphs)[*text-32];
        if(g.w)dxCover(canvas,pen+g.xoff,y+g.yoff,g.w,g.h,(dxBig?dxMaskLarge:dxMask)+g.off,g.w,colour);
        pen+=g.adv;
    }
    return pen-x;
}
constexpr int parameterTextScale = 1;

void printPan(void* canvas, int x, int y, int step, unsigned colour) {
    constexpr const char* panNames[] = {
        "LEFT 9","LEFT 8","LEFT 7","LEFT 6","LEFT 5","LEFT 4","LEFT 3","LEFT 2","LEFT 1",
        "CENTER",
        "RIGHT 1","RIGHT 2","RIGHT 3","RIGHT 4","RIGHT 5","RIGHT 6","RIGHT 7","RIGHT 8","RIGHT 9"
    };
    dxText(canvas, x, y, panNames[step], colour, parameterTextScale);
}

// Note name above the pitch value (pitch 60 = C): letter plus a drawn flat sign, e.g. D♭. Not a font glyph, so it is a small mask.
void printNoteName(void* canvas, int x, int y, int note, unsigned colour) {
    static constexpr char letters[12] = {'C','D','D','E','E','F','G','G','A','A','B','B'};
    static constexpr bool flats[12]   = {0,1,0,1,0,0,1,0,1,0,1,0};
    static constexpr unsigned char flat[5*9] = {
        0,255,0,0,0,
        0,255,0,0,0,
        0,255,0,0,0,
        0,255,0,0,0,
        0,255,255,160,0,
        0,255,0,0,255,
        0,255,0,0,255,
        0,255,0,200,160,
        0,255,255,160,0};
    const int n = ((note % 12) + 12) % 12;
    char text[2] = {letters[n], 0};
    const int letterWidth = dxTextWidth(text);
    const int total = letterWidth + (flats[n] ? 6 : 0);
    int pen = x + (96 - total) / 2;
    const bool cell = dxCell; dxCell = false;
    dxText(canvas, pen, y, text, colour, 1);
    dxCell = cell;
    if (flats[n]) dxCover(canvas, pen + letterWidth + 1, y - 1, 5, 9, flat, 5, colour);
}

// Mini keyboard of the 24 keys (F to E, two octaves, as on the OP-1 Field): 14 white keys 22 px wide, 28 px tall.
// `filled` is a bit per key (bit set = the key has a sound); `sel` is the highlighted key, painted in `hi`.
static void paintKeys(void* canvas, int x0, int y, unsigned filled, int sel, unsigned hi) {
    static constexpr signed char white[12] = {0,-1,1,-1,2,-1,3,4,-1,5,-1,6};
    for (int pass = 0; pass < 2; ++pass)
        for (int k = 0; k < 24; ++k) {
            const int s = k % 12, w = white[s];
            if ((w >= 0) == (pass == 1)) continue;
            const bool on = (filled >> k) & 1;
            if (pass == 0) {
                const int x = x0 + (k / 12 * 7 + w) * 22;
                dxBox(canvas, x, y, 20, 28, k == sel ? hi : on ? OP1F_COLOUR(150,155,162) : OP1F_COLOUR(52,56,62));
            } else {
                int b = k / 12 * 7 + (s == 1 ? 1 : s == 3 ? 2 : s == 5 ? 3 : s == 8 ? 5 : 6);
                dxBox(canvas, x0 + b * 22 - 7, y, 14, 17, k == sel ? hi : on ? OP1F_COLOUR(34,38,44) : OP1F_COLOUR(18,20,24));
            }
        }
}

void printValue(void* canvas, int x, int y, int value, unsigned colour, int half = -1) {
    char text[9], reversed[5];
    unsigned length = 0, count = 0;
    if (value < 0) { text[length++] = '-'; value = -value; }
    do {
        const int next = quotient(value,10);
        reversed[count++] = '0' + value - next * 10;
        value = next;
    } while (value && count < sizeof(reversed));
    while (count) text[length++] = reversed[--count];
    if (half >= 0) {
        text[length++] = '.';
        text[length++] = half ? '5' : '0';
    }
    text[length] = 0;
    dxText(canvas, x, y, text, colour, parameterTextScale);
}
}

static constexpr short fallMeasured[]={15568,16278,16975,17658,18324,18974,19605,20218,20812,21309,21792,22259,22711,23149,23571,23979,24371,24750,25114,25464,25800,26123,26433,26730,27014,27287,27548,27798,28037,28265,28483,28692,28891,29081,29262,29435,29599,29756,29906,30048,30184,30313,30436,30553,30665,30771,30872,30967,31059,31145,31228,31306,31380,31421,31461,31500,31538,31574,31610,31644,31677,31710,31741,31772,31802,31830,31858,31886,31912,31937,31962,31986,32010,32032,32054,32076,32096,32116,32136,32155,32173,32191,32208,32225,32241,32257,32272,32287,32302,32316,32329,32342,32355,32368,32380,32391,32403,32414,32424,32435,32445,32454,32464,32473,32482,32490,32499,32507,32515,32522,32530,32537,32544,32551,32557,32564,32570,32576,32582,32588,32593,32599,32604,32609,32614,32618,32623,32627};
#include "b321.inc"
#include "click323.inc"
// Same result as n/D (toward zero) for any n: a multiply and a shift for |n| below the range where that is exact.
template<int D> static inline int divk(int n){
 constexpr unsigned M=((1u<<22)+D-1)/D,E=M*D-(1u<<22);
 constexpr unsigned B1=0x7fffffffu/M,B2=E?(1u<<22)/E:B1,B=B1<B2?B1:B2;
 const unsigned a=n<0?0u-unsigned(n):unsigned(n);
 const unsigned q=a<B?(a*M)>>22:a/unsigned(D);
 return n<0?-int(q):int(q);
}
#ifndef NDK
#define NDK 15
#define NDT 32536
#endif
static inline int ndShift(int nd,int u){return (nd-64)*u*NDK>>10;} // ND3P noise dynamics (G15 part 5): linear both ways, velocity-proportional
static constexpr int CKMAX=400000; // click amplitude headroom (was clipped at 30000, which squashed the velocity range of loud click types)
#include "corr.inc"
#ifndef CORRFADE
#define CORRFADE 96
#endif
static constexpr short driveComp[128]={256,260,262,266,267,271,273,284,291,302,310,323,331,339,351,361,370,384,393,400,403,404,412,415,416,427,434,440,447,459,463,471,480,493,501,510,518,527,531,535,541,545,554,555,555,559,559,559,563,568,567,569,568,571,570,576,579,586,593,596,602,603,604,601,602,603,604,601,595,592,589,586,584,583,582,582,581,581,580,576,568,564,560,556,552,555,554,549,548,547,550,549,544,543,546,545,544,534,525,516,507,498,493,491,489,486,484,482,484,478,473,468,463,462,457,453,449,374,308,305,302,302,299,297,294,294,291,291}; // DRUM drive gain law: Nord level rises 12.5 dB over the amount range (pdry, v48 and v100), then 3 dB lower from 116
static constexpr short lossGain[192]={4096,4067,4037,4009,3980,3951,3923,3895,3867,3839,3812,3784,3757,3730,3703,3677,3651,3624,3598,3573,3547,3522,3496,3471,3446,3422,3397,3373,3349,3325,3301,3277,3254,3230,3207,3184,3161,3139,3116,3094,3072,3050,3028,3006,2984,2963,2942,2921,2900,2879,2858,2838,2817,2797,2777,2757,2738,2718,2698,2679,2660,2641,2622,2603,2584,2566,2547,2529,2511,2493,2475,2457,2440,2422,2405,2388,2371,2354,2337,2320,2303,2287,2270,2254,2238,2222,2206,2190,2175,2159,2143,2128,2113,2098,2083,2068,2053,2038,2024,2009,1995,1980,1966,1952,1938,1924,1910,1897,1883,1870,1856,1843,1830,1816,1803,1791,1778,1765,1752,1740,1727,1715,1703,1690,1678,1666,1654,1642,1631,1619,1607,1596,1584,1573,1562,1551,1539,1528,1517,1507,1496,1485,1474,1464,1453,1443,1433,1422,1412,1402,1392,1382,1372,1362,1352,1343,1333,1324,1314,1305,1295,1286,1277,1268,1259,1249,1241,1232,1223,1214,1205,1197,1188,1180,1171,1163,1154,1146,1138,1130,1122,1114,1106,1098,1090,1082,1074,1067,1059,1051,1044,1036};
#ifndef FLOSS0
#define FLOSS0 84
#define FLOSS1 82
#define FLOSS2 76
#define FLOSS3 41
#define FLOSS4 27
#define FLOSS5 11
#endif
#ifdef TRAIN
static short top323[32*9*5];
static int adjust[56][10];
#else
#include "adjust.inc"
#include "top.inc"
#endif
#ifdef TRAIN
static int cal[44][6];
static int model[36][8];
static int env320[44][7];
#else
#include "cal.inc"
#include "models.inc"
#include "env.inc"
#endif
static inline void acc2(int*out,unsigned pa,unsigned ia,unsigned da,int Aa,unsigned pb,unsigned ib,unsigned db,int Ab){
 for(int i=0;i<64;i++){out[i]+=sine[pa>>21]*Aa+sine[pb>>21]*Ab;pa+=ia;ia+=da;pb+=ib;ib+=db;}
}
#include "sineh.inc"
static constexpr unsigned HLIM=115000000u; // partials below ~1.1 kHz run at half rate (linear interpolation)
static int quick; // V501: 1 once every one-step-multiply loop has matched its old loop on this unit, -1 if one did not (old loops stay)
// One FM pair over a block: o[i]+=sine[pc+sine[pm]*idx].
static __attribute__((noinline)) void fmOne_old(int*o,unsigned pm,unsigned pc,unsigned inc,unsigned incm,unsigned idx){
#if defined(__bfin__)
     // Same arithmetic as the C loop below, 11 instructions a sample: the loads ride along with the phase adds and
     // each result is stored while the next sample starts. Sample 0 is computed ahead of the loop.
     int t,u;const short*tp;int*rd=o,*wr=o;
#define FM_STEP \
       "%[tp] = %[u];\n\t" \
       "%[tp] = %[tab] + (%[tp] << 1);\n\t" \
       "%[pm] = %[pm] + %[incm] (NS) || %[t] = W[%[tp]] (X) || NOP;\n\t" \
       "%[t] *= %[idx];\n\t" \
       "%[t] = %[t] + %[pc];\n\t" \
       "%[t] >>= 21;\n\t" \
       "%[tp] = %[t];\n\t" \
       "%[tp] = %[tab] + (%[tp] << 1);\n\t" \
       "%[pc] = %[pc] + %[inc] (NS) || %[t] = W[%[tp]] (X) || %[u] = [%[rd]++];\n\t" \
       "%[t] = %[t] + %[u];\n"
#define FM_LOOP \
       "%[tp] = %[u];\n\t" \
       "%[tp] = %[tab] + (%[tp] << 1);\n\t" \
       "%[pm] = %[pm] + %[incm] (NS) || %[t] = W[%[tp]] (X) || NOP;\n\t" \
       "%[t] *= %[idx];\n\t" \
       "%[t] = %[t] + %[pc];\n\t" \
       "%[t] >>= 21;\n\t" \
       "%[tp] = %[t];\n\t" \
       "%[tp] = %[tab] + (%[tp] << 1);\n\t" \
       "%[pc] = %[pc] + %[inc] (NS) || %[t] = W[%[tp]] (X) || %[u] = [%[rd]++];\n\t" \
       "2:\t%[t] = %[t] + %[u];\n\t"
      asm volatile(
       "%[u] = %[pm] >> 21;\n\t"
       FM_STEP
       "\tLSETUP(1f,2f) LC0 = %[n];\n"
       "1:\t%[u] = %[pm] >> 21 || [%[wr]++] = %[t] || NOP;\n\t"
       FM_LOOP
       "[%[wr]++] = %[t];\n"
       :[pm]"+d"(pm),[pc]"+d"(pc),[rd]"+b"(rd),[wr]"+b"(wr),[t]"=&d"(t),[u]"=&d"(u),[tp]"=&a"(tp)
       :[incm]"d"(incm),[inc]"d"(inc),[idx]"d"(idx),[tab]"a"(sine),[n]"a"(63)
       :"memory","LC0","LT0","LB0");
#undef FM_STEP
#undef FM_LOOP
#else
     for(int i=0;i<64;i++){const int m=sine[pm>>21];o[i]+=sine[(pc+(unsigned)m*idx)>>21];pc+=inc;pm+=incm;}
#endif
}
static __attribute__((noinline)) void fmOne_q(int*o,unsigned pm,unsigned pc,unsigned inc,unsigned incm,unsigned idx){
#if defined(__bfin__)
     // Same arithmetic as the C loop below, 11 instructions a sample: the loads ride along with the phase adds and
     // each result is stored while the next sample starts. Sample 0 is computed ahead of the loop.
     int t,u;const short*tp;int*rd=o,*wr=o;
#define FM_STEP \
       "%[tp] = %[u];\n\t" \
       "%[tp] = %[tab] + (%[tp] << 1);\n\t" \
       "%[pm] = %[pm] + %[incm] (NS) || %[t] = W[%[tp]] (X) || NOP;\n\t" \
       "%[t] = %[t] * %[idx] (IS,NS);\n\t" \
       "%[t] = %[t] + %[pc];\n\t" \
       "%[t] >>= 21;\n\t" \
       "%[tp] = %[t];\n\t" \
       "%[tp] = %[tab] + (%[tp] << 1);\n\t" \
       "%[pc] = %[pc] + %[inc] (NS) || %[t] = W[%[tp]] (X) || %[u] = [%[rd]++];\n\t" \
       "%[t] = %[t] + %[u];\n"
#define FM_LOOP \
       "%[tp] = %[u];\n\t" \
       "%[tp] = %[tab] + (%[tp] << 1);\n\t" \
       "%[pm] = %[pm] + %[incm] (NS) || %[t] = W[%[tp]] (X) || NOP;\n\t" \
       "%[t] = %[t] * %[idx] (IS,NS);\n\t" \
       "%[t] = %[t] + %[pc];\n\t" \
       "%[t] >>= 21;\n\t" \
       "%[tp] = %[t];\n\t" \
       "%[tp] = %[tab] + (%[tp] << 1);\n\t" \
       "%[pc] = %[pc] + %[inc] (NS) || %[t] = W[%[tp]] (X) || %[u] = [%[rd]++];\n\t" \
       "2:\t%[t] = %[t] + %[u];\n\t"
      asm volatile(
       "%[u] = %[pm] >> 21;\n\t"
       FM_STEP
       "\tLSETUP(1f,2f) LC0 = %[n];\n"
       "1:\t%[u] = %[pm] >> 21 || [%[wr]++] = %[t] || NOP;\n\t"
       FM_LOOP
       "[%[wr]++] = %[t];\n"
       :[pm]"+d"(pm),[pc]"+d"(pc),[rd]"+b"(rd),[wr]"+b"(wr),[t]"=&d"(t),[u]"=&d"(u),[tp]"=&a"(tp)
       :[incm]"d"(incm),[inc]"d"(inc),[idx]"d"(idx),[tab]"a"(sine),[n]"a"(63)
       :"memory","LC0","LT0","LB0");
#undef FM_STEP
#undef FM_LOOP
#else
     for(int i=0;i<64;i++){const int m=sine[pm>>21];o[i]+=sine[(pc+(unsigned)m*idx)>>21];pc+=inc;pm+=incm;}
#endif
}
static inline void fmOne(int*o,unsigned pm,unsigned pc,unsigned inc,unsigned incm,unsigned idx){
 if(quick>0)fmOne_q(o,pm,pc,inc,incm,idx);else fmOne_old(o,pm,pc,inc,incm,idx);
}
// h[j]+=sineH[a>>20]*(amp>>6) for the 33 half-rate points; a, its step and amp ramp. Same sums as the C loop.
static __attribute__((noinline)) void halfOne_old(int*h,unsigned a,unsigned ia,unsigned da,int amp,int st){
 for(int j=0;j<33;j++){h[j]+=sineH[a>>20]*(amp>>6);a+=ia;ia+=da;amp+=st;}
}
static __attribute__((noinline)) void halfOne_q(int*h,unsigned a,unsigned ia,unsigned da,int amp,int st){
#if defined(__bfin__)
 int t,v;const short*ix;
 asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[t] = %[a] >> 20;\n\t"
  "%[ix] = %[t];\n\t"
  "%[ix] = %[base] + (%[ix] << 0x1);\n\t"
  "%[v] = W[%[ix]] (X);\n\t"
  "%[t] = %[amp] >>> 6;\n\t"
  "%[v] *= %[t];\n\t"
  "%[t] = [%[h]];\n\t"
  "%[t] = %[t] + %[v];\n\t"
  "[%[h]++] = %[t];\n\t"
  "%[a] = %[a] + %[ia];\n\t"
  "%[ia] = %[ia] + %[da];\n"
  "2:\t%[amp] = %[amp] + %[st];\n"
  :[t]"=&d"(t),[v]"=&d"(v),[ix]"=&a"(ix),[h]"+a"(h),[a]"+d"(a),[ia]"+d"(ia),[amp]"+d"(amp)
  :[base]"a"(sineH),[da]"d"(da),[st]"d"(st),[n]"a"(33):"memory","LC0","LT0","LB0");
#else
 halfOne_old(h,a,ia,da,amp,st);
#endif
}
struct HalfAcc{
 int h[34];unsigned pa[40],ia[40],da[40];int A[40],S[40];int n;
 inline void clear(){n=0;}
 inline void add(unsigned p,unsigned i,unsigned d,int aq,int st){pa[n]=p;ia[n]=i;da[n]=d;A[n]=aq;S[n]=st;++n;}
 inline void run(int*out){
  if(!n)return;
  for(int j=0;j<33;j++)h[j]=0;
  if(quick>0){for(int k=0;k<n;k++)halfOne_q(h,pa[k],2*ia[k]+da[k],4*da[k],A[k],2*S[k]);}
  else for(int k=0;k<n;k+=2){
   unsigned a=pa[k],ia1=2*ia[k]+da[k],da1=4*da[k];int Aa=A[k],Sa=2*S[k];
   if(k+1<n){unsigned b=pa[k+1],ib=2*ia[k+1]+da[k+1],db=4*da[k+1];int Ab=A[k+1],Sb=2*S[k+1];
    for(int j=0;j<33;j++){h[j]+=sineH[a>>20]*(Aa>>6)+sineH[b>>20]*(Ab>>6);a+=ia1;ia1+=da1;b+=ib;ib+=db;Aa+=Sa;Ab+=Sb;}
   }else for(int j=0;j<33;j++){h[j]+=sineH[a>>20]*(Aa>>6);a+=ia1;ia1+=da1;Aa+=Sa;}
  }
  for(int j=0;j<32;j++){out[2*j]+=h[j];out[2*j+1]+=(h[j]+h[j+1])>>1;}
 }
};
static inline void accCym(int*out,unsigned p,unsigned inc,int A){ // out[i]+=(sine[p>>21]*A)>>15 over one 64-sample block, phase advancing by inc
#if defined(__bfin__)
 int t1,t2,t3;int*tp;int*cnt;
 asm volatile(
  "%[cnt] = 64;\n\t"
  "LSETUP(1f,2f) LC0 = %[cnt];\n"
  "1:\t%[t1] = %[p] >> 21 || %[t3] = [%[out]] || nop;\n\t"
  "%[tp] = %[t1];\n\t"
  "%[tp] = %[tab] + (%[tp] << 1);\n\t"
  "%[t2] = W[%[tp]] (X);\n\t"
  "%[p] = %[p] + %[inc];\n\t"
  "%[t2] *= %[A];\n\t"
  "%[t2] >>>= 15;\n\t"
  "%[t3] = %[t3] + %[t2] (NS);\n"
  "2:\t[%[out]++] = %[t3];\n"
  :[p]"+d"(p),[out]"+a"(out),[t1]"=&d"(t1),[t2]"=&d"(t2),[t3]"=&d"(t3),[tp]"=&a"(tp),[cnt]"=&a"(cnt)
  :[inc]"d"(inc),[A]"d"(A),[tab]"a"(sine)
  :"memory","LC0","LT0","LB0");
#else
 for(int i=0;i<64;i++){out[i]+=(sine[p>>21]*A)>>15;p+=inc;}
#endif
}
static inline void acc1r(int*out,unsigned p,unsigned inc,unsigned glide,int A,int ramp){ // out[i]+=sineH[p>>20]*(A>>6) over one 64-sample block; phase, increment and amplitude all ramp
#if defined(__bfin__)
 int t1,t2,t3;int*tp;int*cnt;
 asm volatile(
  "%[cnt] = 64;\n\t"
  "LSETUP(1f,2f) LC0 = %[cnt];\n"
  "1:\t%[t1] = %[p] >> 20 || %[t3] = [%[out]] || nop;\n\t"
  "%[tp] = %[t1];\n\t"
  "%[tp] = %[tab] + (%[tp] << 1);\n\t"
  "%[t2] = %[A] >>> 6 || %[t1] = W[%[tp]] (X) || nop;\n\t"
  "%[p] = %[p] + %[inc];\n\t"
  "%[t1] *= %[t2];\n\t"
  "%[inc] = %[inc] + %[glide];\n\t"
  "%[t3] = %[t3] + %[t1];\n\t"
  "2:\t%[A] = %[A] + %[ramp] (NS) || [%[out]++] = %[t3] || nop;\n"
  :[p]"+d"(p),[inc]"+d"(inc),[A]"+d"(A),[out]"+a"(out),[t1]"=&d"(t1),[t2]"=&d"(t2),[t3]"=&d"(t3),[tp]"=&a"(tp),[cnt]"=&a"(cnt)
  :[glide]"d"(glide),[ramp]"d"(ramp),[tab]"a"(sineH)
  :"memory","LC0","LT0","LB0");
#else
 for(int i=0;i<64;i++){out[i]+=sineH[p>>20]*(A>>6);p+=inc;inc+=glide;A+=ramp;}
#endif
}
// V471: acc1r with its pipeline waits filled. Same arithmetic, same order of samples. STORE writes instead of adding.
template<bool STORE> static __attribute__((noinline)) void acc1p_old(int*out,unsigned p,unsigned inc,unsigned glide,int A,int ramp){
#if defined(__bfin__)
 int t1,t2,t3;int*tp;int*cnt;
 if(!STORE)asm volatile(
  "%[cnt] = 64;\n\t"
  "%[t1] = %[p] >> 20;\n\t"
  "%[tp] = %[t1];\n\t"
  "%[tp] = %[tab] + (%[tp] << 1);\n\t"
  "LSETUP(1f,2f) LC0 = %[cnt];\n"
  "1:\t%[t2] = %[A] >>> 6 || %[t1] = W[%[tp]] (X) || nop;\n\t"
  "%[p] = %[p] + %[inc] (NS);\n\t"
  "%[t1] *= %[t2];\n\t"
  "%[t2] = %[p] >> 20 || %[t3] = [%[out]] || nop;\n\t"
  "%[tp] = %[t2];\n\t"
  "%[inc] = %[inc] + %[glide] (NS);\n\t"
  "%[t3] = %[t3] + %[t1];\n\t"
  "%[tp] = %[tab] + (%[tp] << 1);\n"
  "2:\t%[A] = %[A] + %[ramp] (NS) || [%[out]++] = %[t3] || nop;\n"
  :[p]"+d"(p),[inc]"+d"(inc),[A]"+d"(A),[out]"+a"(out),[t1]"=&d"(t1),[t2]"=&d"(t2),[t3]"=&d"(t3),[tp]"=&a"(tp),[cnt]"=&a"(cnt)
  :[glide]"d"(glide),[ramp]"d"(ramp),[tab]"a"(sineH)
  :"memory","LC0","LT0","LB0");
 else asm volatile(
  "%[cnt] = 64;\n\t"
  "%[t1] = %[p] >> 20;\n\t"
  "%[tp] = %[t1];\n\t"
  "%[tp] = %[tab] + (%[tp] << 1);\n\t"
  "LSETUP(1f,2f) LC0 = %[cnt];\n"
  "1:\t%[t2] = %[A] >>> 6 || %[t1] = W[%[tp]] (X) || nop;\n\t"
  "%[p] = %[p] + %[inc] (NS);\n\t"
  "%[t1] *= %[t2];\n\t"
  "%[t2] = %[p] >> 20 || [%[out]++] = %[t1] || nop;\n\t"
  "%[tp] = %[t2];\n\t"
  "%[inc] = %[inc] + %[glide];\n\t"
  "%[A] = %[A] + %[ramp];\n"
  "2:\t%[tp] = %[tab] + (%[tp] << 1);\n"
  :[p]"+d"(p),[inc]"+d"(inc),[A]"+d"(A),[out]"+a"(out),[t1]"=&d"(t1),[t2]"=&d"(t2),[tp]"=&a"(tp),[cnt]"=&a"(cnt)
  :[glide]"d"(glide),[ramp]"d"(ramp),[tab]"a"(sineH)
  :"memory","LC0","LT0","LB0");
 (void)t3;
#else
 for(int i=0;i<64;i++){const int x=sineH[p>>20]*(A>>6);if(STORE)out[i]=x;else out[i]+=x;p+=inc;inc+=glide;A+=ramp;}
#endif
}
template<bool STORE> static __attribute__((noinline)) void acc1p_q(int*out,unsigned p,unsigned inc,unsigned glide,int A,int ramp){
#if defined(__bfin__)
 int t1,t2,t3;int*tp;int*cnt;
 if(!STORE)asm volatile(
  "%[cnt] = 64;\n\t"
  "%[t1] = %[p] >> 20;\n\t"
  "%[tp] = %[t1];\n\t"
  "%[tp] = %[tab] + (%[tp] << 1);\n\t"
  "LSETUP(1f,2f) LC0 = %[cnt];\n"
  "1:\t%[t2] = %[A] >>> 6 || %[t1] = W[%[tp]] (X) || nop;\n\t"
  "%[p] = %[p] + %[inc] (NS);\n\t"
  "%[t1] = %[t1] * %[t2] (IS,NS);\n\t"
  "%[t2] = %[p] >> 20 || %[t3] = [%[out]] || nop;\n\t"
  "%[tp] = %[t2];\n\t"
  "%[inc] = %[inc] + %[glide] (NS);\n\t"
  "%[t3] = %[t3] + %[t1];\n\t"
  "%[tp] = %[tab] + (%[tp] << 1);\n"
  "2:\t%[A] = %[A] + %[ramp] (NS) || [%[out]++] = %[t3] || nop;\n"
  :[p]"+d"(p),[inc]"+d"(inc),[A]"+d"(A),[out]"+a"(out),[t1]"=&d"(t1),[t2]"=&d"(t2),[t3]"=&d"(t3),[tp]"=&a"(tp),[cnt]"=&a"(cnt)
  :[glide]"d"(glide),[ramp]"d"(ramp),[tab]"a"(sineH)
  :"memory","LC0","LT0","LB0");
 else asm volatile(
  "%[cnt] = 64;\n\t"
  "%[t1] = %[p] >> 20;\n\t"
  "%[tp] = %[t1];\n\t"
  "%[tp] = %[tab] + (%[tp] << 1);\n\t"
  "LSETUP(1f,2f) LC0 = %[cnt];\n"
  "1:\t%[t2] = %[A] >>> 6 || %[t1] = W[%[tp]] (X) || nop;\n\t"
  "%[p] = %[p] + %[inc] (NS);\n\t"
  "%[t1] = %[t1] * %[t2] (IS,NS);\n\t"
  "%[t2] = %[p] >> 20 || [%[out]++] = %[t1] || nop;\n\t"
  "%[tp] = %[t2];\n\t"
  "%[inc] = %[inc] + %[glide];\n\t"
  "%[A] = %[A] + %[ramp];\n"
  "2:\t%[tp] = %[tab] + (%[tp] << 1);\n"
  :[p]"+d"(p),[inc]"+d"(inc),[A]"+d"(A),[out]"+a"(out),[t1]"=&d"(t1),[t2]"=&d"(t2),[tp]"=&a"(tp),[cnt]"=&a"(cnt)
  :[glide]"d"(glide),[ramp]"d"(ramp),[tab]"a"(sineH)
  :"memory","LC0","LT0","LB0");
 (void)t3;
#else
 for(int i=0;i<64;i++){const int x=sineH[p>>20]*(A>>6);if(STORE)out[i]=x;else out[i]+=x;p+=inc;inc+=glide;A+=ramp;}
#endif
}
template<bool STORE> static inline void acc1p(int*out,unsigned p,unsigned inc,unsigned glide,int A,int ramp){
 if(quick>0)acc1p_q<STORE>(out,p,inc,glide,A,ramp);else acc1p_old<STORE>(out,p,inc,glide,A,ramp);
}
// V478: a partial whose pitch and level do not move in this block (the usual case once a bend is over): the same samples as acc1p, two instructions fewer per sample.
static __attribute__((noinline)) void acc1k_old(int*out,unsigned p,unsigned inc,int A){
#if defined(__bfin__)
 int t1,t2,t3;int*tp;int*cnt;const int amp=A>>6;
 asm volatile(
  "%[cnt] = 64;\n\t"
  "%[t1] = %[p] >> 20;\n\t"
  "%[tp] = %[t1];\n\t"
  "%[tp] = %[tab] + (%[tp] << 1);\n\t"
  "LSETUP(1f,2f) LC0 = %[cnt];\n"
  "1:\t%[t1] = W[%[tp]] (X);\n\t"
  "%[t3] = [%[out]];\n\t"
  "%[t1] *= %[amp];\n\t"
  "%[p] = %[p] + %[inc] (NS);\n\t"
  "%[t3] = %[t3] + %[t1];\n\t"
  "%[t2] = %[p] >> 20 || [%[out]++] = %[t3] || nop;\n\t"
  "%[tp] = %[t2];\n"
  "2:\t%[tp] = %[tab] + (%[tp] << 1);\n"
  :[p]"+d"(p),[out]"+a"(out),[t1]"=&d"(t1),[t2]"=&d"(t2),[t3]"=&d"(t3),[tp]"=&a"(tp),[cnt]"=&a"(cnt)
  :[inc]"d"(inc),[amp]"d"(amp),[tab]"a"(sineH)
  :"memory","LC0","LT0","LB0");
#else
 const int amp=A>>6;for(int i=0;i<64;i++){out[i]+=sineH[p>>20]*amp;p+=inc;}
#endif
}
static __attribute__((noinline)) void acc1k_q(int*out,unsigned p,unsigned inc,int A){
#if defined(__bfin__)
 int t1,t2,t3;int*tp;int*cnt;const int amp=A>>6;
 asm volatile(
  "%[cnt] = 64;\n\t"
  "%[t1] = %[p] >> 20;\n\t"
  "%[tp] = %[t1];\n\t"
  "%[tp] = %[tab] + (%[tp] << 1);\n\t"
  "LSETUP(1f,2f) LC0 = %[cnt];\n"
  "1:\t%[t1] = W[%[tp]] (X);\n\t"
  "%[t1] = %[t1] * %[amp] (IS,NS) || %[t3] = [%[out]] || nop;\n\t"
  "%[p] = %[p] + %[inc] (NS);\n\t"
  "%[t3] = %[t3] + %[t1];\n\t"
  "%[t2] = %[p] >> 20 || [%[out]++] = %[t3] || nop;\n\t"
  "%[tp] = %[t2];\n"
  "2:\t%[tp] = %[tab] + (%[tp] << 1);\n"
  :[p]"+d"(p),[out]"+a"(out),[t1]"=&d"(t1),[t2]"=&d"(t2),[t3]"=&d"(t3),[tp]"=&a"(tp),[cnt]"=&a"(cnt)
  :[inc]"d"(inc),[amp]"d"(amp),[tab]"a"(sineH)
  :"memory","LC0","LT0","LB0");
#else
 const int amp=A>>6;for(int i=0;i<64;i++){out[i]+=sineH[p>>20]*amp;p+=inc;}
#endif
}
static inline void acc1k(int*out,unsigned p,unsigned inc,int A){
 if(quick>0)acc1k_q(out,p,inc,A);else acc1k_old(out,p,inc,A);
}
// V485: two still partials in one pass. Same integer products and sums as two acc1k calls, so the same samples.
static __attribute__((noinline)) void acc2k(int*out,unsigned pa,unsigned ia,int Aa,unsigned pb,unsigned ib,int Ab){
#if defined(__bfin__)
 int x,y,sum;int*ta;int*tb;int*cnt;const int amp=int(((unsigned)(Aa>>6)&0xffffu)|((unsigned)(Ab>>6)<<16));
 asm volatile(
  "%[cnt] = 64;\n\t"
  "%[x] = %[pa] >> 20;\n\t"
  "%[ta] = %[x];\n\t"
  "%[y] = %[pb] >> 20;\n\t"
  "%[tb] = %[y];\n\t"
  "%[ta] = %[tab] + (%[ta] << 1);\n\t"
  "%[tb] = %[tab] + (%[tb] << 1);\n\t"
  "LSETUP(1f,2f) LC0 = %[cnt];\n"
  "1:\t%[x] = W[%[ta]] (X);\n\t"
  "%[y] = W[%[tb]] (X);\n\t"
  "%[pa] = %[pa] + %[ia] (NS);\n\t"
  "%[pb] = %[pb] + %[ib] (NS);\n\t"
  "A0 = %h[x] * %h[amp] (IS) || %[sum] = [%[out]] || nop;\n\t"
  "A0 += %h[y] * %d[amp] (IS);\n\t"
  "%[x] = %[pa] >> 20;\n\t"
  "%[ta] = %[x];\n\t"
  "%[x] = A0.w;\n\t"
  "%[sum] = %[sum] + %[x];\n\t"
  "%[y] = %[pb] >> 20 || [%[out]++] = %[sum] || nop;\n\t"
  "%[tb] = %[y];\n\t"
  "%[ta] = %[tab] + (%[ta] << 1);\n"
  "2:\t%[tb] = %[tab] + (%[tb] << 1);\n"
  :[pa]"+d"(pa),[pb]"+d"(pb),[out]"+a"(out),[x]"=&d"(x),[y]"=&d"(y),[sum]"=&d"(sum),[ta]"=&a"(ta),[tb]"=&a"(tb),[cnt]"=&a"(cnt)
  :[ia]"d"(ia),[ib]"d"(ib),[amp]"d"(amp),[tab]"a"(sineH)
  :"memory","A0","LC0","LT0","LB0");
#else
 const int a=Aa>>6,b=Ab>>6;for(int i=0;i<64;i++){out[i]+=sineH[pa>>20]*a+sineH[pb>>20]*b;pa+=ia;pb+=ib;}
#endif
}
// Cleared at the first note if the unit's result ever differs from acc1k's.
static int pairOK=0; // V493: pair loop off; saw and HP square squeal on the unit at high notes
static inline void acc2r(int*out,unsigned pa,unsigned ia,unsigned da,int Aa,int Sa,unsigned pb,unsigned ib,unsigned db,int Ab,int Sb){
 for(int i=0;i<64;i++){out[i]+=sineH[pa>>20]*(Aa>>6)+sineH[pb>>20]*(Ab>>6);pa+=ia;ia+=da;pb+=ib;ib+=db;Aa+=Sa;Ab+=Sb;}
}
// One routine for every ramped partial sum. The modal bank lets partials below ~1.1 kHz run at half rate; the harmonic ladders always run at full rate. Full-rate partials go two per pass.
struct PartialSum{
 HalfAcc ha;unsigned fp[34],fi[34],fd[34];int fA[34],fS[34];int nf;
 inline void clear(){ha.clear();nf=0;}
 inline void put(unsigned p,unsigned i,unsigned d,int Ap,int An,bool low){ // phase, increment, increment slope, amplitude now and at block end
  if(!Ap&&!An)return;
  int A=Ap<<10,S=(An-Ap)<<4;
  if(low&&DIAG_HALF&&i+d*32u<HLIM&&i<HLIM)ha.add(p,i,d,A,S);else{fp[nf]=p;fi[nf]=i;fd[nf]=d;fA[nf]=A;fS[nf]=S;++nf;}
 }
 inline void run(int*out){
  fp[nf]=fi[nf]=fd[nf]=0;fA[nf]=fS[nf]=0;
  int wait=-1; // a still partial waiting for a partner
  for(int k=0;k<nf;k++){
   if(!fd[k]&&!fS[k]){
    if(!pairOK||(unsigned)((fA[k]>>6)+32768)>65535u){acc1k(out,fp[k],fi[k],fA[k]);continue;}
    if(wait<0)wait=k;else{acc2k(out,fp[wait],fi[wait],fA[wait],fp[k],fi[k],fA[k]);wait=-1;}
   }else acc1p<false>(out,fp[k],fi[k],fd[k],fA[k],fS[k]);
  }
  if(wait>=0)acc1k(out,fp[wait],fi[wait],fA[wait]);
  ha.run(out);
 }
};
struct Section {
 int x1,x2,y1,y2;
 int tick(int x,const short *b){ // y=clamp((x*b0+x1*b1+x2*b2+y1*b3+y2*b4+8192)>>14); straight-line Blackfin code (the compiler needed ~45 instructions, mostly register shuffling)
#if defined(__bfin__)
  int t1,t2,t3,t4,t5,t6;
  asm volatile(
   "%[t1] = W[%[b]] (X);\n\t"
   "%[t2] = W[%[b] + 2] (X);\n\t"
   "%[t1] *= %[x];\n\t"
   "%[t3] = [%[s]];\n\t"
   "%[t2] *= %[t3];\n\t"
   "%[t4] = [%[s] + 4];\n\t"
   "%[t5] = W[%[b] + 4] (X);\n\t"
   "%[t1] = %[t1] + %[t2];\n\t"
   "%[t5] *= %[t4];\n\t"
   "%[t6] = W[%[b] + 6] (X);\n\t"
   "%[t2] = [%[s] + 8];\n\t"
   "%[t1] = %[t1] + %[t5];\n\t"
   "%[t6] *= %[t2];\n\t"
   "%[t5] = W[%[b] + 8] (X);\n\t"
   "%[t1] = %[t1] + %[t6];\n\t"
   "%[t6] = [%[s] + 12];\n\t"
   "%[t5] *= %[t6];\n\t"
   "%[t1] = %[t1] + %[t5];\n\t"
   "%[t5] = 0x2000 (X);\n\t"
   "%[t1] = %[t1] + %[t5];\n\t"
   "[%[s] + 12] = %[t2];\n\t"
   "%[t1] >>>= 14;\n\t"
   "%[t5] = 0x3fff (X);\n\t"
   "[%[s] + 4] = %[t3];\n\t"
   "%[t1] = MIN(%[t1], %[t5]);\n\t"
   "%[t5] = -0x4000 (X);\n\t"
   "[%[s]] = %[x];\n\t"
   "%[x] = MAX(%[t1], %[t5]);\n\t"
   "[%[s] + 8] = %[x];\n"
   :[x]"+d"(x),[t1]"=&d"(t1),[t2]"=&d"(t2),[t3]"=&d"(t3),[t4]"=&d"(t4),[t5]"=&d"(t5),[t6]"=&d"(t6)
   :[s]"a"(this),[b]"a"(b)
   :"memory");
  return x;
#else
  int y=limit((x*b[0]+x1*b[1]+x2*b[2]+y1*b[3]+y2*b[4]+8192)>>14,-16384,16383);
  x2=x1;x1=x;y2=y1;y1=y;return y;
#endif
 }
 // The whole 64-sample block through this section, in place. Same arithmetic as tick() (inputs fit 16 bits), but coefficients and state stay in registers and two products run per MAC instruction.
 void run(int*buf,const short*b){
#if defined(__bfin__)
  int*p=buf;int*cnt;
  asm volatile(
   "R0 = [%[s]];\n\t"
   "R0 = PACK(R0.L, R0.L);\n\t"
   "R2 = [%[s] + 4];\n\t"
   "R7 = [%[s] + 8];\n\t"
   "R2 = PACK(R7.L, R2.L);\n\t"
   "R4 = [%[s] + 12];\n\t"
   "R7 = W[%[b] + 8] (X);\n\t"
   "R4 = PACK(R7.L, R4.L);\n\t"
   "R3 = W[%[b]] (X);\n\t"
   "R7 = W[%[b] + 2] (X);\n\t"
   "R3 = PACK(R7.L, R3.L);\n\t"
   "R1 = W[%[b] + 4] (X);\n\t"
   "R7 = W[%[b] + 6] (X);\n\t"
   "R1 = PACK(R7.L, R1.L);\n\t"
   "R6 = 0x2000 (X);\n\t"
   "%[cnt] = 64;\n\t"
   "LSETUP(1f,2f) LC0 = %[cnt];\n"
   "1:\tR7 = [%[p]];\n\t"
   "R0 = PACK(R0.H, R7.L);\n\t"
   "A1 = R0.H * R3.H, A0 = R0.L * R3.L (IS);\n\t"
   "A1 += R2.H * R1.H, A0 += R2.L * R1.L (IS);\n\t"
   "A0 += R4.L * R4.H (IS);\n\t"
   "A0 += A1;\n\t"
   "R5 = A0.w;\n\t"
   "R5 = R5 + R6;\n\t"
   "R5 = R5 << 3 (S);\n\t"
   "R5 >>>= 17;\n\t"
   "R4 = PACK(R4.H, R2.H);\n\t"
   "R2 = PACK(R5.L, R0.H);\n\t"
   "R0 = PACK(R0.L, R0.L);\n"
   "2:\t[%[p]++] = R5;\n\t"
   "R7 = R0.L (X);\n\t"
   "[%[s]] = R7;\n\t"
   "R7 = R2.L (X);\n\t"
   "[%[s] + 4] = R7;\n\t"
   "R7 = R2 >>> 16;\n\t"
   "[%[s] + 8] = R7;\n\t"
   "R7 = R4.L (X);\n\t"
   "[%[s] + 12] = R7;\n"
   :[p]"+a"(p),[cnt]"=&a"(cnt)
   :[s]"a"(this),[b]"a"(b)
   :"R0","R1","R2","R3","R4","R5","R6","R7","A0","A1","LC0","LT0","LB0","memory");
#else
  for(int i=0;i<64;i++)buf[i]=tick(buf[i],b);
#endif
 }
};
// Shared coefficients only. The voice has no access to the identity of the preset.
static inline int rateAt(int raw,int soft,int force,int release){
 int x=limit(raw*128-soft*(127-force),0,127*128);
 int n=x>>7,f=x&127;
 int rate=fall[n]+(((fall[limit(n+1,0,127)]-fall[n])*f+64)>>7);
 if(x<(12<<7))rate+=((12<<7)-x)*2;
 return limit((rate*(release<64?256+(64-release)*8:256-(release-64)*3)+128)>>8,1,16000);
}
static unsigned interval320(unsigned beat,int rate,unsigned number){
 if(rate==8)return beat;
 if(rate==7)return (number&1)?quotient(beat*2,3):beat-quotient(beat*2,3);
 return quotient(beat,repeatsPerBeat[limit(rate,0,6)]);
}
#include "transfer.inc"
#include "shape.inc"
// Metal wave C3 (NordWave 32, G12/G13A): three sine FM pairs. Carriers 646.8, 1209.3 and 1736.4 Hz at note 60, all scaled
// by 2^((note-60)/32). Spectra sets the modulator ratio (about sqrt 2 per 8 steps); the peak swing is 4700 Hz at Tone Freq 64 and grows with
// its square (G20; 0: pure sines).
// 1024 * 2^(n/64), n = 0..63: the engine's power-of-two table
static constexpr short cymPow[64]={1024,1035,1046,1058,1069,1081,1093,1105,1117,1129,1141,1154,1166,1179,1192,1205,1218,1231,1244,1258,1272,1286,1300,1314,1328,1342,1357,1372,1387,1402,1417,1433,1448,1464,1480,1496,1512,1529,1545,1562,1579,1596,1614,1631,1649,1667,1685,1704,1722,1741,1760,1779,1798,1818,1838,1858,1878,1898,1919,1940,1961,1983,2004,2026};
static constexpr unsigned c3Car[3]={62991000u,117775000u,169107000u};
static constexpr unsigned short c3Ratio[17]={57,81,114,161,241,341,483,683,1024,1448,2048,2896,4344,6144,8689,12288,17378}; // modulator/carrier Q10, Spectra 0,8..127

#include "harmbank.inc"
#include "resbank.inc"
#include "dbank.inc"
#include "hwave.inc"
static constexpr short hmK[11]={126,186,81,175,193,295,317,212,213,121,257}; /* H2..H5 unused slots aside: last three are d1, d5, P1 from the G18 knob sweep */
static constexpr short mdK[14]={162,129,190,68,150,190,200,214,200,279,267,150,75,168};
static constexpr short hbKA[16]={104,89,103,146,138,98,136,136,82,49,145,172,154,134,66,100};
static constexpr short hbA1[10]={-96,-78,-38,-12,-3,-2,0,0,0,0};
static inline int isq(unsigned v){unsigned r=0,b=1u<<30;while(b>v)b>>=2;while(b){if(v>=r+b){v-=r+b;r=(r>>1)+b;}else r>>=1;b>>=2;}return (int)r;}
static inline int dbq(int d8){if(d8<=-700)return 0;int e=(d8*85)>>6;int qq=e>>6,rr=e&63;int r=cymPow[rr];return qq<0?r>>(-qq):r<<qq;}
// ND3P G25: the HP square also high-passes its lower oscillator (x = partial / upper fundamental, Q8; 64 = 6 dB).
static inline int hbHp(int x){ static constexpr short v[5]={-340,-340,-212,-149,-106};
 if(x>=256)return 0;
 if(x>=224)return -106*(256-x)/32;
 if(x<=32)return -340;
 int i=(x-32)>>6; return v[i+1]+(((v[i+2<5?i+2:4]-v[i+1])*((x-32)&63))>>6); }
#ifndef HB_ROLL
#define HB_ROLL 1
#endif
// V500: the ND3P tone filter, measured (G26: one shape, 268 partials, 0.13 dB). d8 units (64 = 6 dB), u = log2(f/cutoff) Q8.
static inline int hbLp(int u){ static constexpr short h[25]={-2,-3,-4,-6,-10,-13,-18,-26,-35,-48,-64,-84,-109,-140,-176,-219,-267,-316,-366,-415,-463,-513,-562,-612,-661};
 int x=u+640;
 if(x<=0)return x<=-384?0:h[0]*(x+384)/384;
 const int i=x>>6;
 if(i>=24){int v=h[24]-(((x-(24<<6))*49)>>6);return v<-800?-800:v;}
 return h[i]+(((h[i+1]-h[i])*(x&63))>>6); }
// Cutoff in octaves above the note (Q8): Tone Freq 0,14,28,45,64,90,127 by the note's frequency (rQ8: 256 = 261.6 Hz).
// ND3P level against Tone Freq (G32) for T2, C1, R1, R2; Q8 gain at Tone Freq 0, 28, 64, 127.
static inline int g32Gain(int wave,int tf){ static constexpr unsigned short t[4][4]={{455,455,455,203},{1440,1019,287,362},{722,573,722,322},{643,406,511,406}};
 const int i=wave==8?0:wave==30?1:wave==33?2:wave==34?3:-1;
 if(i<0)return 256;
 return tf<28?t[i][0]+divk<28>((t[i][1]-t[i][0])*tf):tf<64?t[i][1]+divk<36>((t[i][2]-t[i][1])*(tf-28)):t[i][2]+divk<63>((t[i][3]-t[i][2])*(tf-64)); }
static inline int hbCut(int tf,int r){ static constexpr short t[7]={0,14,28,45,64,90,127},p[6]={32,64,128,256,512,2048};
 static constexpr short c[7][6]={{-159,-159,-169,-169,-169,-161},{228,74,-26,-87,-128,-143},{701,471,282,123,13,-92},{1014,765,545,346,177,-3},{1326,1073,829,609,415,156},{1646,1393,1142,909,701,466},{3072,2816,2560,2304,2048,1792}};
 int i=0;while(i<5&&tf>=t[i+1])++i;
 if(r<p[0])r=p[0];
 if(r>p[5])r=p[5];
 int j=0;while(j<4&&r>=p[j+1])++j;
 const int fr=((r-p[j])<<8)/(p[j+1]-p[j]);
 const int a=c[i][j]+(((c[i][j+1]-c[i][j])*fr)>>8),b=c[i+1][j]+(((c[i+1][j+1]-c[i+1][j])*fr)>>8);
 return a+(b-a)*(tf-t[i])/(t[i+1]-t[i]); }
// Fixed top-end roll-off (G27), against absolute frequency; x = harmonic position*256 (1.02 Hz a unit).
static inline int hbRoll(int x){ static constexpr short v[11]={0,0,-7,-24,-62,-98,-117,-165,-191,-207,-223};
 const int i=x>>11; if(i>=10)return v[10]; return HB_ROLL?v[i]+(((v[i+1]-v[i])*(x&2047))>>11):0; }
static inline int hbGat(int fi,int ff,int m){m=limit(m,1,24);return (hbG[fi][m-1]*(256-ff)+hbG[fi+1][m-1]*ff)>>8;}
static inline int hbGx(int fi,int ff,int x8,bool flat=false){ // position x8 = harmonic position*256 at the 261.6 Hz grid
 if(x8<=256)return 0;
 int m=x8>>8,fr=x8&255;
 if(m>=24){int g24=hbGat(fi,ff,24),g20=hbGat(fi,ff,20);return limit(g24+(flat&&g24>g20?0:g24-g20)*(x8-(24<<8))/(4<<8),-720,0);} // V499 flat: on high notes a rising tail (measurement noise) must not boost upper harmonics
 int g0=hbGat(fi,ff,m),g1=hbGat(fi,ff,m+1);return g0+(((g1-g0)*fr)>>8);
}
static constexpr unsigned fmEdge[128]={6086,8562,12043,16941,23829,33519,47149,66321,93290,131224,184583,259640,365218,457678,573545,718745,900705,1128731,1414484,1772579,2221331,2783690,3488418,4371557,5478274,5725914,5984749,6255284,6538048,6833594,7142500,7465370,7802835,8155555,8524219,8909548,9312296,9733250,10173232,10633103,11113763,11938033,12823436,13774507,14796116,15893494,17072260,18338452,19698553,21159528,22728859,24414581,26225328,28170372,30259673,32503930,34914637,36731980,38643918,40655375,42771530,44997833,47340017,49804114,52396471,55123762,57993012,61011609,64187327,67528345,71043266,74741142,78631497,79849298,81085959,82341773,83617036,84912049,86227120,87562557,88918677,90295799,91694250,93114359,94556462,96020899,97508017,99018166,100551704,103041949,105593868,108208986,110888870,113635124,116449390,119333355,122288743,125317324,128420909,131601358,134860574,138200506,141623154,145130568,148724845,152711383,156804780,161007899,165323682,169755149,174305400,178977620,183775078,188701130,193759224,198952900,204285791,220084268,237104524,255441044,275195622,296477924,319406096,344107423,370719031,399388653,430275445,463550872};
static constexpr unsigned short fmRatio[128]={179,182,185,188,191,194,197,200,203,206,210,213,216,220,223,227,230,231,232,233,234,234,235,236,237,238,238,239,240,241,242,242,243,254,265,277,289,302,315,329,344,359,374,391,408,425,444,464,483,505,528,551,576,601,628,656,686,720,758,796,838,881,926,973,1024,1069,1117,1166,1218,1272,1328,1387,1448,1512,1579,1649,1722,1798,1878,1961,2048,2138,2234,2333,2435,2543,2656,2773,2896,3046,3205,3371,3546,3730,3925,4128,4342,4534,4734,4943,5162,5390,5628,5877,6137,6408,6691,6987,7295,7618,7955,8306,8673,9057,9458,9877,10314,10771,11247,11745,12265,12809,13376,13968,14586,15232,15906,17357};
static inline int fmNode(int sp){return sp<6?0:sp<18?1:sp<32?2:sp<48?3:sp<68?4:sp<80?5:sp<96?6:7;}
#include "lvl.inc"
// ND3P EQ (G14 parts 3+4, noise through the EQ): dry + gain * band-pass, a bell at CC25. Band-pass Q is 0.5 when
// cutting and 2.0 when boosting; this matches every measured setting to within the recording noise (about 1 dB).
static inline int mq15(int s,int c){return (s>>15)*c+(((s&32767)*c)>>15);}
static inline int mq12(int s,int c){return (s>>12)*c+(((s&4095)*c)>>12);}
static inline __attribute__((always_inline)) int mq14(int s,int c){return (s>>14)*c+(((s&16383)*c)>>14);}
// Per-sample forms of floor(s*c >> n), same result as mq14/mq15/mq12 but from 16-bit multiplies (much cheaper on the Blackfin).
// loop14/loop15 need 0 <= c <= 65535; loop12s needs a signed 16-bit c.
static inline int loop14(int s,int c){
#if defined(__bfin__)
 int h,l;asm("A1 = %d2 * %h3 (M), A0 = %h2 * %h3 (FU);\n\t%0 = A1.w;\n\t%1 = A0.w;\n\t%0 <<= 2;\n\t%1 >>= 14;\n\t%0 = %0 + %1;":"=&d"(h),"=&d"(l):"d"(s),"d"(c):"A0","A1");return h;
#else
 return mq14(s,c);
#endif
}
static inline int loop15(int s,int c){
#if defined(__bfin__)
 int h,l;asm("A1 = %d2 * %h3 (M), A0 = %h2 * %h3 (FU);\n\t%0 = A1.w;\n\t%1 = A0.w;\n\t%0 <<= 1;\n\t%1 >>= 15;\n\t%0 = %0 + %1;":"=&d"(h),"=&d"(l):"d"(s),"d"(c):"A0","A1");return h;
#else
 return (s>>15)*c+(((s&32767)*c)>>15);
#endif
}
static inline int loop12(int s,int c){ // 0 <= c <= 65535
#if defined(__bfin__)
 int h,l;asm("A1 = %d2 * %h3 (M), A0 = %h2 * %h3 (FU);\n\t%0 = A1.w;\n\t%1 = A0.w;\n\t%0 <<= 4;\n\t%1 >>= 12;\n\t%0 = %0 + %1;":"=&d"(h),"=&d"(l):"d"(s),"d"(c):"A0","A1");return h;
#else
 return mq12(s,c);
#endif
}
// One section of the metal bank's filter cascade, 64 samples in place. c: a1, a2, a3 (all 0..65535) and k.
template<bool HP>static inline void sqSection(int*b,const int*c,int&z1,int&z2){
 int s1=z1,s2=z2;
#if defined(__bfin__)
 int v3,v1,d,t;const unsigned ca=(unsigned)c[0]|((unsigned)c[1]<<16),cb=(unsigned)c[2]|((unsigned)c[3]<<16);
 if(HP){
  asm volatile(
   "LSETUP(1f,2f) LC0 = %[n];\n"
   "1:\t%[v3] = [%[b]];\n\t"
   "%[v3] = %[v3] - %[s2];\n\t"
   "A1 = %d[s1] * %h[ca] (M), A0 = %h[s1] * %h[ca] (FU);\n\t"
   "%[v1] = A1.w;\n\t%[t] = A0.w;\n\t%[v1] <<= 2;\n\t%[t] >>= 14;\n\t"
   "%[v1] = %[v1] + %[t];\n\t"
   "A1 = %d[v3] * %d[ca] (M), A0 = %h[v3] * %d[ca] (FU);\n\t"
   "%[d] = A1.w;\n\t%[t] = A0.w;\n\t%[d] <<= 2;\n\t%[t] >>= 14;\n\t"
   "%[v1] = %[v1] + %[d];\n\t%[v1] = %[v1] + %[t];\n\t"
   "A1 = %d[s1] * %d[ca] (M), A0 = %h[s1] * %d[ca] (FU);\n\t"
   "%[d] = A1.w;\n\t%[t] = A0.w;\n\t%[d] <<= 2;\n\t%[t] >>= 14;\n\t"
   "%[d] = %[d] + %[t];\n\t"
   "A1 = %d[v3] * %h[cb] (M), A0 = %h[v3] * %h[cb] (FU);\n\t"
   "%[v3] = A1.w;\n\t%[t] = A0.w;\n\t%[v3] <<= 2;\n\t%[t] >>= 14;\n\t"
   "%[d] = %[d] + %[v3];\n\t%[d] = %[d] + %[t];\n\t"
   "%[t] = %[v1] << 1;\n\t%[s1] = %[t] - %[s1];\n\t"
   "%[d] = %[s2] + %[d];\n\t%[t] = %[d] << 1;\n\t%[s2] = %[t] - %[s2];\n\t"
   "A1 = %d[v1] * %d[cb] (M), A0 = %h[v1] * %d[cb] (FU);\n\t"
   "%[v3] = A1.w;\n\t%[t] = A0.w;\n\t%[v3] <<= 2;\n\t%[t] >>= 14;\n\t"
   "%[v3] = %[v3] + %[t];\n\t"
   "%[t] = [%[b]];\n\t%[t] = %[t] - %[v3];\n\t%[t] = %[t] - %[d];\n"
   "2:\t[%[b]++] = %[t];\n"
   :[s1]"+d"(s1),[s2]"+d"(s2),[v3]"=&d"(v3),[v1]"=&d"(v1),[d]"=&d"(d),[t]"=&d"(t),[b]"+a"(b)
   :[ca]"d"(ca),[cb]"d"(cb),[n]"a"(64):"memory","A0","A1","LC0","LT0","LB0");
 }else{
  asm volatile(
   "LSETUP(1f,2f) LC0 = %[n];\n"
   "1:\t%[v3] = [%[b]];\n\t"
   "%[v3] = %[v3] - %[s2];\n\t"
   "A1 = %d[s1] * %h[ca] (M), A0 = %h[s1] * %h[ca] (FU);\n\t"
   "%[v1] = A1.w;\n\t%[t] = A0.w;\n\t%[v1] <<= 2;\n\t%[t] >>= 14;\n\t"
   "%[v1] = %[v1] + %[t];\n\t"
   "A1 = %d[v3] * %d[ca] (M), A0 = %h[v3] * %d[ca] (FU);\n\t"
   "%[d] = A1.w;\n\t%[t] = A0.w;\n\t%[d] <<= 2;\n\t%[t] >>= 14;\n\t"
   "%[v1] = %[v1] + %[d];\n\t%[v1] = %[v1] + %[t];\n\t"
   "A1 = %d[s1] * %d[ca] (M), A0 = %h[s1] * %d[ca] (FU);\n\t"
   "%[d] = A1.w;\n\t%[t] = A0.w;\n\t%[d] <<= 2;\n\t%[t] >>= 14;\n\t"
   "%[d] = %[d] + %[t];\n\t"
   "A1 = %d[v3] * %h[cb] (M), A0 = %h[v3] * %h[cb] (FU);\n\t"
   "%[v3] = A1.w;\n\t%[t] = A0.w;\n\t%[v3] <<= 2;\n\t%[t] >>= 14;\n\t"
   "%[d] = %[d] + %[v3];\n\t%[d] = %[d] + %[t];\n\t"
   "%[t] = %[v1] << 1;\n\t%[s1] = %[t] - %[s1];\n\t"
   "%[d] = %[s2] + %[d];\n\t%[t] = %[d] << 1;\n\t%[s2] = %[t] - %[s2];\n\t"
   "\n2:\t[%[b]++] = %[d];\n"
   :[s1]"+d"(s1),[s2]"+d"(s2),[v3]"=&d"(v3),[v1]"=&d"(v1),[d]"=&d"(d),[t]"=&d"(t),[b]"+a"(b)
   :[ca]"d"(ca),[cb]"d"(cb),[n]"a"(64):"memory","A0","A1","LC0","LT0","LB0");
 }
#else
 for(int i=0;i<64;i++){
  const int x=b[i],v3=x-s2,v1=loop14(s1,c[0])+loop14(v3,c[1]),v2=s2+loop14(s1,c[1])+loop14(v3,c[2]);
  s1=2*v1-s1;s2=2*v2-s2;
  b[i]=HP?x-loop14(v1,c[3])-v2:v2;
 }
#endif
 z1=s1;z2=s2;
}
static inline int loop12s(int s,int c){
#if defined(__bfin__)
 int h,l;asm("A1 = %h3 * %h2 (M), A0 = %h3 * %d2 (IS);\n\t%0 = A0.w;\n\t%1 = A1.w;\n\t%0 <<= 4;\n\t%1 >>>= 12;\n\t%0 = %0 + %1;":"=&d"(h),"=&d"(l):"d"(s),"d"(c):"A0","A1");return h;
#else
 return (s>>12)*c+(((s&4095)*c)>>12);
#endif
}
// Metal waves C1 and C2 (NordWave 30, 31): six plain (aliasing) square oscillators into a 4-pole high-pass and a
// 4-pole low-pass. Pitch scales all six by (note+36)/96; Spectra and Tone Freq only move the filter (G12).
static constexpr unsigned sqInc[2][6]={{33958485u,45731176u,51107189u,60898935u,79130633u,84216420u},
{33958485u,53136829u,58308320u,81789423u,84896213u,115165506u}};
// {high-pass cut (1/64 oct above 1 kHz), 1/Q Q14, low-pass cut, 1/Q Q14, level (1/64 oct)}
static constexpr short sqLaw[5][5]={
 {72,16686,202,32767,-57},   // Spectra 0
 {122,16676,186,32767,0},    // Spectra 64, Tone Freq 64
 {120,29734,215,14665,-119}, // Spectra 127
 {35,29469,259,32767,-317},  // Tone Freq 0
 {131,14831,230,22685,27}};  // Tone Freq 127
static constexpr short sqTan[18]={292,348,414,493,588,701,837,1001,1200,1444,1746,2128,2625,3297,4268,5831,8908,18727}; // tan(pi f/fs) Q12, quarter octaves from 1 kHz
#define SQGAIN 283
#define FMGAIN 345
// ND3P noise filter (G15): trapezoidal state-variable 2-pole sections. One cut-off law for every type; the 24 dB types
// are two sections 1.75x below and above it; HI CUT is a high-pass, band-pass and low-pass that move at their own rates.
#define NZK 362
static constexpr int nzCut[17]={-324,-182,-132,-89,-59,-30,5,32,55,80,101,131,154,174,195,221,250}; // cut-off at CC 0,8..120,127, 1/64 octave above 1 kHz
static constexpr int nzRes[5]={27307,16384,9362,4965,3277}; // 1/Q in Q14 at resonance 0,32,64,96,127
static constexpr short nzGain[8][5]={{0,0,0,0,0},{0,-11,-37,-79,-98},{32,37,56,68,72},{-3,-30,-63,-103,-124},{1,-24,-75,-142,-173},{16,-11,-43,-131,-189},{-1,-51,-113,-183,-215},{0,-32,-53,-43,-32}}; // output level per type and resonance, 1/64 octave of amplitude
static constexpr int nzHi[9][7]={{-175,40960,-80,46811,192,11703,74},{-101,34860,-16,46811,193,11703,28},{-43,21278,56,33437,191,12507,0},{3,14629,108,17430,198,11299,-3},{46,14124,133,13213,204,9870,-10},{80,13213,155,9695,213,8233,-16},{120,12227,224,7250,182,8623,40},{148,10708,239,5851,203,6554,30},{203,17809,255,5407,227,14629,87}}; // HI CUT at CC 0,16..112,127: hp cut,1/Q, bp cut,1/Q, lp cut,1/Q, level
// Type 7 above resonance 32 (G15 part 3, G23): the ND3P rings with a sharp peak that follows the cut-off knob. Same
// three sections, retuned at these cut-offs for resonance 64,96,127: hp (from the cut-off law), hp 1/Q, bp (from the law), bp 1/Q, lp shift, level
static constexpr int nzAt[9]={0,8,16,32,64,96,112,120,127};
static constexpr int nzBump[9]={-58,-101,-69,-64,-48,-80,-32,-5,-16};
static constexpr int nzPeak[9][3][6]={
 {{200,48000,46,8258,18,282},{200,48000,52,3801,17,271},{200,48000,43,410,16,471}},
 {{150,48000,-12,3244,4,350},{128,48000,-13,819,7,390},{107,48000,-10,573,11,383}},
 {{113,48000,-1,6619,1,261},{86,48000,-6,1032,5,353},{78,48000,-6,754,6,348}},
 {{81,37190,-1,4833,0,244},{49,41746,0,1671,0,261},{23,47006,0,901,0,270}},
 {{42,9896,1,5030,0,109},{28,7258,3,2310,0,115},{18,7209,6,1835,0,90}},
 {{43,17498,3,7307,0,32},{23,19988,12,2753,0,52},{11,19595,13,1032,0,94}},
 {{-16,11944,17,4866,23,-62},{-3,10519,21,2605,16,-46},{7,15303,22,1229,10,29}},
 {{-21,17826,19,2572,7,-11},{10,7127,20,705,-15,84},{-3,16171,20,459,14,75}},
 {{2,48000,13,3228,-1,186},{60,48000,15,1393,-1,323},{40,48000,16,442,-1,387}}};
static constexpr int nzSplit[5]={52,26,11,4,0}; // 24 dB types: half-distance of the two sections; resonance pulls them together
// Low 32 bits of (a*b)>>S (S up to 16) from three 32-bit multiplies.
template<int S> static inline unsigned mulsh(unsigned a,unsigned b){const unsigned al=a&65535u,bl=b&65535u;return (((a>>16)*b)<<(16-S))+((al*(b>>16))<<(16-S))+((al*bl)>>S);}
// Low 32 bits of (a*b)>>10 from three 32-bit multiplies (the general 64-bit multiply is a library routine).
static inline unsigned mul10u(unsigned a,unsigned b){const unsigned al=a&65535u,bl=b&65535u;return (((a>>16)*b)<<6)+((al*(b>>16))<<6)+((al*bl)>>10);}
static inline unsigned mul10s(int a,int b){const unsigned al=unsigned(a)&65535u,bl=unsigned(b)&65535u;return ((unsigned(a>>16)*unsigned(b))<<6)+((al*unsigned(b>>16))<<6)+((al*bl)>>10);}
static inline int nzKnot(int a,int b,int c,int d,int e,int r){int t[5]={a,b,c,d,e};int i=r>>5,f=r&31;if(i>3){i=3;f=32;}const int n=(t[i+1]-t[i])*f;return t[i]+(i==3?divk<31>(n):n/32);}
// one 2-pole section over a block, samples scaled by 64. TY: 0 low-pass, 1 high-pass, 2 band-pass
template<int TY> static __attribute__((noinline)) void nzRun_old(int*t,int*st,int a1,int a2,int a3,int k){
 int s1=st[0],s2=st[1];
#if defined(__bfin__)
 // Hand-written: the same sums as the C loop below, result for result, in about a quarter of the instructions.
 // a1,a2,a3,k are 0..65535 and travel two to a register.
 const unsigned c12=(unsigned)a1|((unsigned)a2<<16),c3k=(unsigned)a3|((unsigned)k<<16);
 int x,t1,t2,t3;
 if(TY==0){
  asm volatile(
   "LSETUP(1f,2f) LC0 = %[n];\n"
   "1:\n\t"
   "%[x] = [%[p]];\n\t"
   "%[x] = %[x] - %[s2];\n\t"
   "A1 = %d[s1] * %h[c12] (M), A0 = %h[s1] * %h[c12] (FU);\n\t"
   "A1 += %d[x] * %d[c12] (M), A0 += %h[x] * %d[c12] (FU);\n\t"
   "A0 = A0 >> 14;\n\t"
   "%[t1] = A1.w;\n\t"
   "%[t2] = A0.w;\n\t"
   "%[t1] <<= 2;\n\t"
   "%[t1] = %[t1] + %[t2];\n\t"
   "A1 = %d[s1] * %d[c12] (M), A0 = %h[s1] * %d[c12] (FU);\n\t"
   "A1 += %d[x] * %h[c3k] (M), A0 += %h[x] * %h[c3k] (FU);\n\t"
   "A0 = A0 >> 14;\n\t"
   "%[t2] = A1.w;\n\t"
   "%[t3] = A0.w;\n\t"
   "%[t2] <<= 2;\n\t"
   "%[t2] = %[t2] + %[t3];\n\t"
   "%[t2] = %[t2] + %[s2];\n\t"
   "%[x] = %[t1] << 1;\n\t"
   "%[s1] = %[x] - %[s1];\n\t"
   "%[x] = %[t2] << 1;\n\t"
   "%[s2] = %[x] - %[s2];\n\t"
   "2:\t[%[p]++] = %[t2];\n\t"
   :[p]"+a"(t),[s1]"+d"(s1),[s2]"+d"(s2),[x]"=&d"(x),[t1]"=&d"(t1),[t2]"=&d"(t2),[t3]"=&d"(t3)
   :[c12]"d"(c12),[c3k]"d"(c3k),[n]"a"(64)
   :"memory","A0","A1","LC0","LT0","LB0");
 }else if(TY==1){
  asm volatile(
   "LSETUP(1f,2f) LC0 = %[n];\n"
   "1:\n\t"
   "%[x] = [%[p]];\n\t"
   "%[x] = %[x] - %[s2];\n\t"
   "A1 = %d[s1] * %h[c12] (M), A0 = %h[s1] * %h[c12] (FU);\n\t"
   "A1 += %d[x] * %d[c12] (M), A0 += %h[x] * %d[c12] (FU);\n\t"
   "A0 = A0 >> 14;\n\t"
   "%[t1] = A1.w;\n\t"
   "%[t2] = A0.w;\n\t"
   "%[t1] <<= 2;\n\t"
   "%[t1] = %[t1] + %[t2];\n\t"
   "A1 = %d[s1] * %d[c12] (M), A0 = %h[s1] * %d[c12] (FU);\n\t"
   "A1 += %d[x] * %h[c3k] (M), A0 += %h[x] * %h[c3k] (FU);\n\t"
   "A0 = A0 >> 14;\n\t"
   "%[t2] = A1.w;\n\t"
   "%[t3] = A0.w;\n\t"
   "%[t2] <<= 2;\n\t"
   "%[t2] = %[t2] + %[t3];\n\t"
   "%[t2] = %[t2] + %[s2];\n\t"
   "%[x] = %[t1] << 1;\n\t"
   "%[s1] = %[x] - %[s1];\n\t"
   "%[x] = %[t2] << 1;\n\t"
   "%[s2] = %[x] - %[s2];\n\t"
   "A1 = %d[t1] * %d[c3k] (M), A0 = %h[t1] * %d[c3k] (FU);\n\t"
   "%[t3] = A1.w;\n\t"
   "%[x] = A0.w;\n\t"
   "%[x] >>= 14;\n\t"
   "%[t3] <<= 2;\n\t"
   "%[t3] = %[t3] + %[x];\n\t"
   "%[x] = [%[p]];\n\t"
   "%[x] = %[x] - %[t3];\n\t"
   "%[x] = %[x] - %[t2];\n\t"
   "2:\t[%[p]++] = %[x];\n\t"
   :[p]"+a"(t),[s1]"+d"(s1),[s2]"+d"(s2),[x]"=&d"(x),[t1]"=&d"(t1),[t2]"=&d"(t2),[t3]"=&d"(t3)
   :[c12]"d"(c12),[c3k]"d"(c3k),[n]"a"(64)
   :"memory","A0","A1","LC0","LT0","LB0");
 }else{
  asm volatile(
   "LSETUP(1f,2f) LC0 = %[n];\n"
   "1:\n\t"
   "%[x] = [%[p]];\n\t"
   "%[x] = %[x] - %[s2];\n\t"
   "A1 = %d[s1] * %h[c12] (M), A0 = %h[s1] * %h[c12] (FU);\n\t"
   "A1 += %d[x] * %d[c12] (M), A0 += %h[x] * %d[c12] (FU);\n\t"
   "A0 = A0 >> 14;\n\t"
   "%[t1] = A1.w;\n\t"
   "%[t2] = A0.w;\n\t"
   "%[t1] <<= 2;\n\t"
   "%[t1] = %[t1] + %[t2];\n\t"
   "A1 = %d[s1] * %d[c12] (M), A0 = %h[s1] * %d[c12] (FU);\n\t"
   "A1 += %d[x] * %h[c3k] (M), A0 += %h[x] * %h[c3k] (FU);\n\t"
   "A0 = A0 >> 14;\n\t"
   "%[t2] = A1.w;\n\t"
   "%[t3] = A0.w;\n\t"
   "%[t2] <<= 2;\n\t"
   "%[t2] = %[t2] + %[t3];\n\t"
   "%[t2] = %[t2] + %[s2];\n\t"
   "%[x] = %[t1] << 1;\n\t"
   "%[s1] = %[x] - %[s1];\n\t"
   "%[x] = %[t2] << 1;\n\t"
   "%[s2] = %[x] - %[s2];\n\t"
   "A1 = %d[t1] * %d[c3k] (M), A0 = %h[t1] * %d[c3k] (FU);\n\t"
   "%[t3] = A1.w;\n\t"
   "%[x] = A0.w;\n\t"
   "%[x] >>= 14;\n\t"
   "%[t3] <<= 2;\n\t"
   "%[t3] = %[t3] + %[x];\n\t"
   "2:\t[%[p]++] = %[t3];\n\t"
   :[p]"+a"(t),[s1]"+d"(s1),[s2]"+d"(s2),[x]"=&d"(x),[t1]"=&d"(t1),[t2]"=&d"(t2),[t3]"=&d"(t3)
   :[c12]"d"(c12),[c3k]"d"(c3k),[n]"a"(64)
   :"memory","A0","A1","LC0","LT0","LB0");
 }
#else
 for(int j=0;j<64;j++){
  const int x=t[j],v3=x-s2,v1=int(((long long)s1*a1+(long long)v3*a2)>>14),v2=s2+int(((long long)s1*a2+(long long)v3*a3)>>14);
  s1=2*v1-s1;s2=2*v2-s2;
  t[j]=TY==0?v2:TY==1?x-mq14(v1,k)-v2:mq14(v1,k);
 }
#endif
 st[0]=s1;st[1]=s2;
}
// one 2-pole section over a block, samples scaled by 64. TY: 0 low-pass, 1 high-pass, 2 band-pass
template<int TY> static void nzRun(int*t,int*st,int a1,int a2,int a3,int k){
 int s1=st[0],s2=st[1];
#if defined(__bfin__)
 // Hand-written: the same sums as the C loop below, result for result, in about a quarter of the instructions.
 // a1,a2,a3,k are 0..65535 and travel two to a register.
 const unsigned c12=(unsigned)a1|((unsigned)a2<<16),c3k=(unsigned)a3|((unsigned)k<<16);
 int x,t1,t2,t3;
 if(TY==0){
  asm volatile(
   "LSETUP(1f,2f) LC0 = %[n];\n"
   "1:\n\t"
   "%[x] = [%[p]];\n\t"
   "%[x] = %[x] - %[s2];\n\t"
   "A1 = %d[s1] * %h[c12] (M), A0 = %h[s1] * %h[c12] (FU);\n\t"
   "A1 += %d[x] * %d[c12] (M), A0 += %h[x] * %d[c12] (FU);\n\t"
   "A0 = A0 >> 14;\n\t"
   "%[t1] = A1.w;\n\t"
   "%[t2] = A0.w;\n\t"
   "%[t1] <<= 2;\n\t"
   "%[t1] = %[t1] + %[t2];\n\t"
   "A1 = %d[s1] * %d[c12] (M), A0 = %h[s1] * %d[c12] (FU);\n\t"
   "A1 += %d[x] * %h[c3k] (M), A0 += %h[x] * %h[c3k] (FU);\n\t"
   "A0 = A0 >> 14;\n\t"
   "%[t2] = A1.w;\n\t"
   "%[t3] = A0.w;\n\t"
   "%[t2] <<= 2;\n\t"
   "%[t2] = %[t2] + %[t3];\n\t"
   "%[t2] = %[t2] + %[s2];\n\t"
   "%[x] = %[t1] << 1;\n\t"
   "%[s1] = %[x] - %[s1];\n\t"
   "%[x] = %[t2] << 1;\n\t"
   "2:\t%[s2] = %[x] - %[s2] (NS) || [%[p]++] = %[t2];\n\t"
   :[p]"+a"(t),[s1]"+d"(s1),[s2]"+d"(s2),[x]"=&d"(x),[t1]"=&d"(t1),[t2]"=&d"(t2),[t3]"=&d"(t3)
   :[c12]"d"(c12),[c3k]"d"(c3k),[n]"a"(64)
   :"memory","A0","A1","LC0","LT0","LB0");
 }else if(TY==1){
  asm volatile(
   "LSETUP(1f,2f) LC0 = %[n];\n"
   "1:\n\t"
   "%[x] = [%[p]];\n\t"
   "%[x] = %[x] - %[s2];\n\t"
   "A1 = %d[s1] * %h[c12] (M), A0 = %h[s1] * %h[c12] (FU);\n\t"
   "A1 += %d[x] * %d[c12] (M), A0 += %h[x] * %d[c12] (FU);\n\t"
   "A0 = A0 >> 14;\n\t"
   "%[t1] = A1.w;\n\t"
   "%[t2] = A0.w;\n\t"
   "%[t1] <<= 2;\n\t"
   "%[t1] = %[t1] + %[t2];\n\t"
   "A1 = %d[s1] * %d[c12] (M), A0 = %h[s1] * %d[c12] (FU);\n\t"
   "A1 += %d[x] * %h[c3k] (M), A0 += %h[x] * %h[c3k] (FU);\n\t"
   "A0 = A0 >> 14;\n\t"
   "%[t2] = A1.w;\n\t"
   "%[t3] = A0.w;\n\t"
   "%[t2] <<= 2;\n\t"
   "%[t2] = %[t2] + %[t3];\n\t"
   "%[t2] = %[t2] + %[s2];\n\t"
   "%[x] = %[t1] << 1;\n\t"
   "%[s1] = %[x] - %[s1];\n\t"
   "%[x] = %[t2] << 1;\n\t"
   "%[s2] = %[x] - %[s2];\n\t"
   "A1 = %d[t1] * %d[c3k] (M), A0 = %h[t1] * %d[c3k] (FU);\n\t"
   "%[t3] = A1.w;\n\t"
   "%[x] = A0.w;\n\t"
   "%[x] >>= 14;\n\t"
   "%[t3] <<= 2;\n\t"
   "%[t3] = %[t3] + %[x] (NS) || %[x] = [%[p]];\n\t"
   "%[x] = %[x] - %[t3];\n\t"
   "%[x] = %[x] - %[t2];\n\t"
   "2:\t[%[p]++] = %[x];\n\t"
   :[p]"+a"(t),[s1]"+d"(s1),[s2]"+d"(s2),[x]"=&d"(x),[t1]"=&d"(t1),[t2]"=&d"(t2),[t3]"=&d"(t3)
   :[c12]"d"(c12),[c3k]"d"(c3k),[n]"a"(64)
   :"memory","A0","A1","LC0","LT0","LB0");
 }else{
  asm volatile(
   "LSETUP(1f,2f) LC0 = %[n];\n"
   "1:\n\t"
   "%[x] = [%[p]];\n\t"
   "%[x] = %[x] - %[s2];\n\t"
   "A1 = %d[s1] * %h[c12] (M), A0 = %h[s1] * %h[c12] (FU);\n\t"
   "A1 += %d[x] * %d[c12] (M), A0 += %h[x] * %d[c12] (FU);\n\t"
   "A0 = A0 >> 14;\n\t"
   "%[t1] = A1.w;\n\t"
   "%[t2] = A0.w;\n\t"
   "%[t1] <<= 2;\n\t"
   "%[t1] = %[t1] + %[t2];\n\t"
   "A1 = %d[s1] * %d[c12] (M), A0 = %h[s1] * %d[c12] (FU);\n\t"
   "A1 += %d[x] * %h[c3k] (M), A0 += %h[x] * %h[c3k] (FU);\n\t"
   "A0 = A0 >> 14;\n\t"
   "%[t2] = A1.w;\n\t"
   "%[t3] = A0.w;\n\t"
   "%[t2] <<= 2;\n\t"
   "%[t2] = %[t2] + %[t3];\n\t"
   "%[t2] = %[t2] + %[s2];\n\t"
   "%[x] = %[t1] << 1;\n\t"
   "%[s1] = %[x] - %[s1];\n\t"
   "%[x] = %[t2] << 1;\n\t"
   "%[s2] = %[x] - %[s2];\n\t"
   "A1 = %d[t1] * %d[c3k] (M), A0 = %h[t1] * %d[c3k] (FU);\n\t"
   "%[t3] = A1.w;\n\t"
   "%[x] = A0.w;\n\t"
   "%[x] >>= 14;\n\t"
   "%[t3] <<= 2;\n\t"
   "%[t3] = %[t3] + %[x];\n\t"
   "2:\t[%[p]++] = %[t3];\n\t"
   :[p]"+a"(t),[s1]"+d"(s1),[s2]"+d"(s2),[x]"=&d"(x),[t1]"=&d"(t1),[t2]"=&d"(t2),[t3]"=&d"(t3)
   :[c12]"d"(c12),[c3k]"d"(c3k),[n]"a"(64)
   :"memory","A0","A1","LC0","LT0","LB0");
 }
#else
 for(int j=0;j<64;j++){
  const int x=t[j],v3=x-s2,v1=int(((long long)s1*a1+(long long)v3*a2)>>14),v2=s2+int(((long long)s1*a2+(long long)v3*a3)>>14);
  s1=2*v1-s1;s2=2*v2-s2;
  t[j]=TY==0?v2:TY==1?x-mq14(v1,k)-v2:mq14(v1,k);
 }
#endif
 st[0]=s1;st[1]=s2;
}
// Divisors are written out as constants so no call to the divide routine is needed.
static inline int eqLaw(const int*t,int cc){int i=cc>>3,f=cc&7;const int n=(t[i+1]-t[i])*f;return t[i]+(i==15?divk<7>(n):n/8);}
// Boosting also turns the whole signal down (same at every frequency): 0 dB up to CC26=64, then to -11.5 dB at 127,
// so the loudest bell is about +12 dB net.
static constexpr int eqAtt[17]={4096,4096,4096,4096,4096,4096,4096,4096,4096,3779,3180,2384,1894,1650,1453,1266,1090};
static constexpr int eqTan[17]={117,229,397,588,869,1203,1788,2362,3138,4130,5489,7997,10287,13539,18148,25190,36393}; // tan(pi*fc/44100) Q15, CC25 = 0,8..120,127: 50 Hz .. 11.8 kHz
static constexpr int eqMix[17]={-7731,-7419,-7218,-6817,-6735,-6134,-3585,-2393,0,121,1390,4428,6588,9469,14220,20931,28595}; // (linear gain-1)/Q, Q12, CC26 = 0,8..120,127: -25 .. +23.5 dB, 64 = flat
struct Memo {int n,d,q;};
// The last division done at one place for this voice: most are asked again unchanged block after block.
static inline int memoDiv(Memo&m,int n,int d){if(m.d!=d||m.n!=n){m.n=n;m.d=d;m.q=n/d;}return m.q;}
// kept out of runVoice: inlining it pushes the voice's jumps out of range
static __attribute__((noinline)) void nzRing(int res,int cut,int f0,int*cf,int*kk,int&lv){
 int j=0;while(j<7&&cut>=nzAt[j+1])j++;
 const int cr=((cut-nzAt[j])<<8)/(nzAt[j+1]-nzAt[j]),a=res-32,s=a>=64?2:a>>5,ar=a-32*s;
 const int base[6]={cf[0],kk[0],cf[1],kk[1],0,0};int w[6];
 for(int n=0;n<6;n++){
  const int at=(n==0||n==2)?f0:0;
  const int hi=at+nzPeak[j][s][n]+(((nzPeak[j+1][s][n]-nzPeak[j][s][n])*cr)>>8);
  const int lo=s?at+nzPeak[j][s-1][n]+(((nzPeak[j+1][s-1][n]-nzPeak[j][s-1][n])*cr)>>8):base[n];
  w[n]=lo+(s==2?divk<31>((hi-lo)*ar):(hi-lo)*ar/32);
 }
 cf[0]=w[0];kk[0]=w[1];cf[1]=w[2];kk[1]=w[3];cf[2]+=w[4];lv+=w[5];
 // keeps the level even while the two sections trade places between resonance 32 and 64
 if(res<64){const int tri=16-(res<48?48-res:res-48),h=nzBump[j]+(((nzBump[j+1]-nzBump[j])*cr)>>8);lv+=h*tri/16;}
}
struct B2 {
 Memo memo[10];
 int hold329,count329;
 unsigned pending,prior,vel,pad,stamp,group,age,rng,phase,inc,beat,next;
 int shift,filtered,nextVelocity,secondWet,eq2,nz[6];
 int clickSmooth,retention,oct,attackInc,attackGain,tilt,spread; unsigned repeatNumber; unsigned short faintTone,faintNoise; unsigned short gainL,gainR; short hist[512]; // the last 12 ms before panning, for a voice taken over
 int left,right,tone,noise,click,tl,nl,eq,bend,env,ndEnv,stop,held,repeats,memTone,tcar,ncar,tlin,nlin,ngate,tfrac,nfrac,punch,punchN,p[ControlCount];
 Section first,second,c1,c2,pk;
 unsigned bph[24]; int bankRatio; unsigned mph; int hp[2][18]; unsigned char hn[2]; unsigned hrc; unsigned pkKey; int pkC[6]; int dAp[16]; unsigned dRc[14]; int ndc; unsigned amKey,amRq,amRho; short amH[16],amB[16]; unsigned char amN,amN2;
 void strike(){
  for(Memo&m:memo)m.d=0;
  hold329=count329=0;age=eq=eq2=stop=0;tcar=ncar=tfrac=nfrac=0;env=ndEnv=32767;first=second=c1=c2=Section{};
  int force=vel;
  int wave=limit(p[NordWave],1,35);
  auto m=model[wave];auto nf=model[limit(p[NoiseFilter],0,7)];
  int gain=(wave>=30&&wave<=32)?36:wave>=33?64:wave>=19&&wave<=25?152:128;
  int driveV=(force*(192+force/2)+128)>>8;
  int linV=force*255/(192+force*force/256); // ND3P velocity law (G11): amplitude is linear in velocity for every wave; cancels the output velocity gain
  int excite=linV;
  tone=limit(((((p[ToneLevel]*excite*gain)>>7)*(256+m[0]))>>8)*lvg(lvT,p[ToneLevel])>>9,0,30000); // tone amplitude is stored halved (one bit of headroom); the output multiply below doubles it back
  if(p[NoiseCurve]==1)noise=limit(noise*400>>8,0,30000);
  if(p[ToneCurve]==3)tone=limit(tone*2,0,30000);
  noise=limit((p[NoiseLevel]*linV*lvg(lvN,p[NoiseLevel]))>>8,0,30000);
  int ct=limit(p[ClickType]-2,0,11);
  int cv=limit((divk<127>(force*force*1020)+2)/(192+((force*force)>>8)),1,1024); // x4 resolution so quiet strikes keep a click // together with the output velocity gain this gives amplitude ~ (vel/127)^2
  // ND3P click (G16): one level law for every type (CC 0,8..120,127), one gain per type, velocity^2 (cv).
  static constexpr unsigned short clickLaw[17]={0,172,531,1190,2140,3315,5314,7169,9235,11626,14303,18215,21401,24856,28539,32767,32767};
  static constexpr unsigned clickGain[12]={68786,53395,105317,80816,75858,77179,78073,71203,69984,54325,60954,75422};
  {const int L=limit(p[Transient],0,127)+(p[Transient]>=127),n=L>>3,f=L&7;
   const int law=n<16?clickLaw[n]+((clickLaw[n+1]-clickLaw[n])*f>>3):clickLaw[16];
   click=p[ClickType]<2?0:limit((int)((((unsigned long long)clickGain[ct]*(unsigned)law>>15)*(unsigned)cv)>>9),0,CKMAX);}
  {int ra=p[Decay];
   if(p[ToneCurve]==7){int u=127-force;if(u>126)u=126;int N=12+(p[ToneSoft]*115+63)/127;
    int dd=N-ra-4,dl=(dd*u*1480)>>17;if(dd<0&&dl<dd)dl=dd;if(dd>0)dl+=(dl*(u<92?92-u:0)*dd*151)>>20;int lo=-((u*51)>>8)-((u*u*115)>>15);{int c3=(u*u*u*25)>>18;if(c3>-lo)lo=-c3;}int hi=127-ra;if(hi<0)hi=0;
    ra=limit(ra+limit(dl,lo,hi),0,127);}
   tl=rate327(wave,ra,0,force,p[ReleaseTime]);}
  {int ra=p[NoiseDecay];
   if(p[NoiseCurve]==6){int u=127-force;if(u>126)u=126;int N=12+(p[NoiseSoft]*115+63)/127;
    int dd=N-ra-4,dl=(dd*u*1480)>>17;if(dd<0&&dl<dd)dl=dd;if(dd>0)dl+=(dl*(u<92?92-u:0)*dd*151)>>20;int lo=-((u*51)>>8)-((u*u*115)>>15);{int c3=(u*u*u*25)>>18;if(c3>-lo)lo=-c3;}int hi=127-ra;if(hi<0)hi=0;
    ra=limit(ra+limit(dl,lo,hi),0,127);}
   nl=rate327(36+limit(p[NoiseFilter],0,7),ra,0,force,p[ReleaseTime])*214>>8;} // ND3P: noise follows the tone decay law, 1.2x longer, same for every noise filter (G08/G10)
  // Shared wave and noise-filter response, evaluated only on a strike.
  auto tc=cal[wave];auto nc=cal[36+limit(p[NoiseFilter],0,7)];
  int tg=((wave>=2&&wave<=6)||(wave>=19&&wave<=25)||wave==7||wave==8||wave==13||(wave>=17&&wave<=18))?256+((tc[1]*(force-80))>>6):256+((tc[0]*(p[ToneFreq]-64)+tc[1]*(force-80)+tc[2]*(p[Spectra]-64))>>6);
  int ng=256+((nc[0]*(p[Cutoff]-64)+nc[1]*(force-80)+nc[2]*(p[Resonance]-64))>>6);
  tone=limit((tone*limit(tg,48,512))>>8,0,30000);(void)ng;
  tone=limit((tone*g32Gain(wave,p[ToneFreq]))>>8,0,30000);
  attackGain=p[Attack]?0:32768;
  attackInc=p[Attack]?limit(quotient(32768,8+p[Attack]*p[Attack]/2),1,32768):0;
  // Taper shared color corrections at the ends so the whole knob remains useful.
  shift=((nf[2]+((nc[3]*(p[Cutoff]-64)+nc[4]*(p[Resonance]-64)+nc[5]*(force-80))>>6))*p[Cutoff]*(127-p[Cutoff]))>>12;
  tilt=(limit(m[3],-30,30)*p[ToneFreq]*(127-p[ToneFreq]))>>12;
  spread=(m[7]*p[Spectra]*(127-p[Spectra]))>>12;
  if(wave>=30&&wave<=32){tilt=0;spread=0;}
  auto n=adjust[36+limit(p[NoiseFilter],0,7)];
  auto m2=adjust[wave];
  int cut=p[Cutoff], pitch=p[NotePitch]&127;
  int i=cut>>5,j=pitch>>5;
  int ngain=n[i]+(((n[i+1]-n[i])*(cut&31))>>5);
  static const short waveLevel[36]={256,199,451,297,359,264,156,256,256,173,116,162,241,479,166,119,122,133,272,315,539,363,875,207,369,345,270,196,424,306,156,156,55,227,427,256}; // one level per wave (G09, pitch 60, v127): the Nord's own wave levels
  int tgain=waveLevel[limit(wave,0,35)]-256; // one level per wave; level versus pitch is a shared law below
  {int dp=56-pitch;if(dp>0&&(wave<30||wave>32)&&(wave<9||wave>12)&&wave!=33&&wave!=34){tone=limit((tone*lossGain[limit(dp*dp*2/25,0,191)])>>12,0,30000);}}
  tone=limit((tone*(256+tgain))>>8,0,30000);
  { // shared tone-filter loss: a closed TONE FREQ filter removes broadband energy; zero at full open
    constexpr int fk[6]={0,20,60,80,100,120};  // stored ToneFreq knots (then 127 = 0 dB)
    static const int fdb[7]={FLOSS0,FLOSS1,FLOSS2,FLOSS3,FLOSS4,FLOSS5,0}; // loss in 1/16 dB
    int f=limit(p[ToneFreq],0,127),a=0;while(a<5&&f>=fk[a+1])++a;
    int hiK=a<5?fk[a+1]:127,loK=fk[a];
    int loss=fdb[a]+(((fdb[a+1]-fdb[a])*(f-loK))/(hiK-loK));
    if((wave<30||wave>32)&&!((wave>=2&&wave<=6)||(wave>=19&&wave<=25)||wave==7||wave==8||wave==13||(wave>=17&&wave<=18)))tone=limit((tone*lossGain[limit(loss,0,191)])>>12,0,30000);
  }
  (void)ngain;
  if(p[ToneLevel]&&tone<8)tone=8;
  if(p[NoiseLevel]&&noise<16)noise=16;
  shift+=n[5+i]+(((n[6+i]-n[5+i])*(cut&31))>>5);
  int b=bendUnits(p[BendAmount]);
  // ND3P bend (G17): frequency = f0*(1 + B*exp(-t/tau)). B (Q10) grows about 2^(1/4) per panel step and follows velocity
  // linearly, tau follows Bend Time; the offset is limited to about 19 kHz (inc is 1/12 of the oscillator frequency).
  static constexpr int bendUp[51]={0,29,62,97,136,179,225,255,287,383,495,625,777,952,1022,1096,1599,2284,2652,3072,3399,3758,4516,5415,6482,7523,8723,10108,11704,13714,16060,18799,21996,25849,30367,35667,41882,49050,58101,68813,82209,98202,117250,139981,167191,199680,237133,281600,334286,396820,471040};
  static constexpr int bendDown[9]={0,-133,-276,-430,-594,-696,-799,-901,-1009};
  static constexpr unsigned short bendKeep[17]={14632,21109,25514,27986,29541,30507,31221,31600,31850,32016,32156,32296,32393,32489,32578,32664,32752}; // exp(-64 samples / tau), Q15, Bend Time 0,8..120,127
  const int depth=b<0?bendDown[b<-8?8:-b]:bendUp[b>50?50:b];
  {const int T=limit(p[BendTime],0,127)+(p[BendTime]>=127),n=T>>3,f=T&7;
    retention=n<16?bendKeep[n]+((bendKeep[n+1]-bendKeep[n])*f>>3):bendKeep[16];}
  
  if(wave>=10&&wave<=12)for(int k=0;k<6;k++)bph[k]=0; // FM2-4 start their pairs in phase
  if(wave==8||wave==33||wave==34){for(int k=0;k<7;k++)bph[k]=0;bph[7]=32767;bph[8]=bph[9]=0;} // T2, R1, R2; bph[7] is T2's second partial gain
  mph=0;phase=0;inc=(notePitchStep(limit(p[NotePitch]==ExplicitPitchZero?0:p[NotePitch],0,255))>>14)*2731;
  static constexpr unsigned short semiUp[12]={32768,34716,36781,38968,41285,43740,46341,49097,52016,55109,58386,61858}; // Q15, 2^(k/12)
  const int up=(oct+48)/12-4,rest=oct-up*12; // whole octaves and semitones 0..11
  if(rest)inc=unsigned((static_cast<unsigned long long>(inc)*semiUp[rest])>>15);
   if(wave>=30&&wave<=32){
   int np=p[NotePitch]==ExplicitPitchZero?0:limit(p[NotePitch],0,255);
   int half=(np&127)*2+(np>=128?1:0);
   int r;
   if(wave<32){r=((half+72)*1024)/192;}
   else{const int e=half-120,q=e>>6,rr=e&63;r=cymPow[rr];if(q>0)r<<=q;else r>>=-q;}
   if(rest)r=int((static_cast<long long>(r)*semiUp[rest])>>15);
   if(up>0){r<<=up;}
   if(up<0){r>>=-up;}
   bankRatio=limit(r,1,60000);
   for(int k=0;k<24;k++)bph[k]=wave==32?0u:unsigned(k+1)*0x9E3779B9u;
   for(int k=0;k<8;k++)hp[0][k]=0;
  }
 if(up>0)inc=limit(int(inc),0,0x3fffffff>>up)<<up;
  if(up<0)inc>>=-up;
  memTone=clickSmooth=filtered=0;faintTone=faintNoise=0;secondWet=-1;for(int k=0;k<6;k++)nz[k]=0;
  const int bcap=limit(int(154200000u/((inc>>10)+1)),0,600000);
  bend=limit(divk<127>(depth*force),-1008,bcap);
  const int mode327=limit(p[NoiseFilter],0,7);
  int d0=0;
  int d1=0;
  int d5=0;
  int d6=0;
  int d7=0;
  int d8=0;
  int d9=0;
  int d10=0;
  int d11=0;
  int d12=0;
  int d13=0;
  int d14=0;
  int d15=0;
  int d16=0;
  int d17=0;
  int trim327=d10;(void)d0;
  if(wave>=19&&wave<=25&&trim327<0)trim327=trim327*limit((pitch-28)*8,0,128)>>7;
  if(wave==13)trim327=0;
  tone=strike327(tone,trim327,velocity327+wave*2,force);
  noise=strike327(noise,d1+d11,velocity327+72+mode327*2,force);
  click=limit(click,0,CKMAX); // click velocity law is the same for every type on the ND3P: amplitude ~ velocity^2
  nl=limit(nl*(256+limit(d13+d15,-200,400))>>8,1,16000);
  if(mode327!=6&&mode327!=1&&mode327!=3)shift+=mode327==7?(limit(d5+d17,-28,28)*limit((122-cut)*8,0,64)>>6):limit(d5+d17,-28,28);
  tilt+=limit(d6+d16,-28,28);
  spread+=limit(d7,-28,28);
  if(!((wave>=2&&wave<=4)||wave==8||wave==9||wave==13||(wave>=19&&wave<=21)||(wave>=23&&wave<=25)||wave==33||wave==34))inc+=(inc>>12)*limit(d9,-120,120);
  int down=limit(64-p[ReleaseTime],0,64);
  int added=(down*down*(down+16))>>6;
  if(wave>=13&&wave<=29)tl=tl*199>>8; // ND3P: H, D and P waves decay at 35 dB/s where A, F, C, R decay at 45 (G09/G11, identical at every pitch and velocity)
  tl=limit(tl+added,1,16000);
  nl=limit(nl+added,1,16000);
  // ND3P decay shapes (G16/G21). Linear (CC 7-9) and the noise gate (CC 10-11) share one length per decay setting.
  // Tone CC 10-11 (stored 6, punch): the normal decay plus an extra 1.93*vel/127 that fades out linearly.
  static constexpr unsigned short gateLen[9]={7,28,69,172,348,682,1482,2860,5502}; // 64-sample blocks at decay 0,16..112,127
  auto length=[](int d){d=limit(d,0,127)+(d>=127);const int n=d>>4,f=d&15;return n<8?gateLen[n]+((gateLen[n+1]-gateLen[n])*f>>4):(int)gateLen[8];};
  tlin=p[ToneCurve]==1?(tone<<8)/length(p[Decay])+1:0;
  nlin=p[NoiseCurve]==1?(noise<<8)/length(p[NoiseDecay])+1:0;
  ngate=p[NoiseCurve]==5?length(p[NoiseDecay]):0;
  punch=punchN=0;
  if(p[ToneCurve]==6){
   punch=divk<127>(494*limit(vel,0,127)); // Q8
   const int e=divk<27>((limit(p[Decay],0,127)-48)*64),q=e>>6,r=e&63;
   punchN=q<10?19*cymPow[r]>>(10-q):19; // 28 ms at decay 48, twice as long every 27 steps
  }

 }
};
static_assert(sizeof(B2)<=3152,"state");
extern "C" void binghi_reset(unsigned, unsigned, void*) OP1F_NAMED("binghi_reset");
extern "C" void binghi_reset(unsigned, unsigned, void* state) {
 auto& v=*static_cast<B2*>(state);
 v.pending=v.left=v.right=v.tone=v.noise=v.click=v.held=v.repeats=0;
}

static constexpr unsigned char map50[]={0,0,3,3,5,5,5,8,8,10,10,10,13,13,15,15,15,18,18,18,20,20,23,23,23,25,25,28,28,28,30,30,33,33,33,36,36,38,38,38,41,41,43,43,43,46,46,48,48,48,51,51,51,53,53,56,56,56,58,58,61,61,61,64,64,66,66,66,69,69,71,71,71,74,74,76,76,76,79,79,79,81,81,84,84,84,86,86,89,89,89,91,91,94,94,94,97,97,99,99,99,102,102,104,104,104,107,107,109,109,109,112,112,112,114,114,117,117,117,119,119,122,122,122,124,124,127,127};
static constexpr unsigned char map18[]={0,0,0,0,7,7,7,7,7,7,7,14,14,14,14,14,14,14,21,21,21,21,21,21,21,28,28,28,28,28,28,28,35,35,35,35,35,35,35,42,42,42,42,42,42,42,49,49,49,49,49,49,49,56,56,56,56,56,56,56,64,64,64,64,64,64,64,64,71,71,71,71,71,71,71,78,78,78,78,78,78,78,85,85,85,85,85,85,85,92,92,92,92,92,92,92,99,99,99,99,99,99,99,106,106,106,106,106,106,106,113,113,113,113,113,113,113,120,120,120,120,120,120,120,127,127,127,127};
static constexpr unsigned char map9[]={0,0,0,0,0,0,0,0,15,15,15,15,15,15,15,15,15,15,15,15,15,15,29,29,29,29,29,29,29,29,29,29,29,29,29,29,43,43,43,43,43,43,43,43,43,43,43,43,43,43,57,57,57,57,57,57,57,57,57,57,57,57,57,57,71,71,71,71,71,71,71,71,71,71,71,71,71,71,85,85,85,85,85,85,85,85,85,85,85,85,85,85,99,99,99,99,99,99,99,99,99,99,99,99,99,99,113,113,113,113,113,113,113,113,113,113,113,113,113,113,127,127,127,127,127,127,127,127};
static constexpr unsigned char map20[]={0,0,0,0,6,6,6,6,6,6,13,13,13,13,13,13,19,19,19,19,19,19,19,25,25,25,25,25,25,32,32,32,32,32,32,38,38,38,38,38,38,38,44,44,44,44,44,44,51,51,51,51,51,51,57,57,57,57,57,57,57,64,64,64,64,64,64,70,70,70,70,70,70,70,76,76,76,76,76,76,83,83,83,83,83,83,89,89,89,89,89,89,89,95,95,95,95,95,95,102,102,102,102,102,102,108,108,108,108,108,108,108,114,114,114,114,114,114,121,121,121,121,121,121,127,127,127,127};
static constexpr unsigned char map99[]={0,0,2,3,4,4,6,7,8,9,9,11,12,13,13,15,16,17,18,18,20,21,22,22,24,25,26,27,27,29,30,31,32,32,34,35,36,36,38,39,40,41,41,43,44,45,45,47,48,49,50,50,52,53,54,54,56,57,58,59,59,61,62,63,64,64,66,67,68,68,70,71,72,73,73,75,76,77,77,79,80,81,82,82,84,85,86,86,88,89,90,91,91,93,94,95,96,96,98,99,100,100,102,103,104,105,105,107,108,109,109,111,112,113,114,114,116,117,118,118,120,121,122,123,123,125,126,127};
static void canonical320(int *p){
 p[Pan]=map18[p[Pan]&127];
 p[EqGain]=map18[p[EqGain]&127];
 p[NoiseDyn]=map18[p[NoiseDyn]&127];
 p[ToneDyn]=map9[p[ToneDyn]&127];
 p[Resonance]=map20[p[Resonance]&127];
 p[Spectra]=map99[p[Spectra]&127];
 p[ToneFreq]=map50[p[ToneFreq]&127];
 p[Decay]=map50[p[Decay]&127];
 p[ToneSoft]=map50[p[ToneSoft]&127];
 p[NoiseSoft]=map50[p[NoiseSoft]&127];
 p[BendTime]=map50[p[BendTime]&127];
 p[NoiseDecay]=map50[p[NoiseDecay]&127];
 p[Cutoff]=map50[p[Cutoff]&127];
 p[Transient]=map50[p[Transient]&127];
 if(p[Level]<128)p[Level]=map50[p[Level]&127]; // above 127 = KEY LEVEL 51..100
 p[Attack]=map50[p[Attack]&127];
 p[ReleaseTime]=map50[p[ReleaseTime]&127];
 p[NoiseLevel]=map50[p[NoiseLevel]&127];
 p[ToneLevel]=map50[p[ToneLevel]&127];
 p[EqFrequency]=map50[p[EqFrequency]&127];
 p[Drive]=map50[p[Drive]&127];
 if(p[ClickType]<2){p[Transient]=0;p[ClickType]=2;}
 if(p[NordWave]==1){p[ToneFreq]=127;p[ToneDyn]=0;}
 if(p[NordWave]==1||p[NordWave]==7)p[Spectra]=0;
}
static inline int bodyGain320(int modelIndex,int block){
 auto y=env320[modelIndex];
 if(block>=252)return 256+y[6];
 int i=block<4?0:block<12?1:block<28?2:block<60?3:block<124?4:5;
 int f=block+4-(4<<i);
 return 256+y[i]+(((y[i+1]-y[i])*f)>>(i+2));
}
// Last step of a voice block: x1.575, saturate to 16 bits, fade envelope, pan, and the doubled stereo output.
// The Blackfin loop gives the same numbers as the C loop, in about half the instructions.
template<bool FLAT> static inline void outStage_old(const int*buf,const unsigned short*edge,int*out,int trim,int gl,int gr,int&l,int&r,short*hp){
#if defined(__bfin__)
 int y,R,h,pl=l,pr=r;const int*b=buf;const unsigned short*e=edge;int*o=out;
 if(FLAT)
 asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[y] = [%[b]++];\n\t"
  "%[y] *= %[k];\n\t"
  "%[y] >>>= 10;\n\t"
  "%[y] = %[y] << 16 (S);\n\t"
  "%[y] >>>= 16;\n\t"
  "W[%[hp]++] = %[y];\n\t"
  "%[R] = %[y];\n\t"
  "%[y] *= %[gl];\n\t"   // y = L
  "%[R] *= %[gr];\n\t"   // R
  "%[pl] >>>= 1;\n\t"
  "%[h] = %[y] >>> 1;\n\t"
  "%[h] = %[h] + %[pl];\n\t"
  "[%[o]++] = %[h];\n\t"
  "%[pr] >>>= 1;\n\t"
  "%[h] = %[R] >>> 1;\n\t"
  "%[h] = %[h] + %[pr];\n\t"
  "[%[o]++] = %[h];\n\t"
  "[%[o]++] = %[y];\n\t"
  "[%[o]++] = %[R];\n\t"
  "%[pl] = %[y];\n\t"
  "2:\t%[pr] = %[R];\n"
  :[y]"=&d"(y),[R]"=&d"(R),[h]"=&d"(h),[pl]"+d"(pl),[pr]"+d"(pr),[b]"+a"(b),[o]"+a"(o),[hp]"+a"(hp)
  :[k]"d"(trim),[gl]"d"(gl),[gr]"d"(gr),[n]"a"(64):"memory","LC0","LT0","LB0");
 else
 asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[y] = [%[b]++];\n\t"
  "%[y] *= %[k];\n\t"
  "%[y] >>>= 10;\n\t"
  "%[y] = %[y] << 16 (S);\n\t"
  "%[y] >>>= 16;\n\t"
  "%[R] = W[%[e]++] (Z);\n\t"
  "%[y] *= %[R];\n\t"
  "%[y] >>>= 15;\n\t"
  "W[%[hp]++] = %[y];\n\t"
  "%[R] = %[y];\n\t"
  "%[y] *= %[gl];\n\t"   // y = L
  "%[R] *= %[gr];\n\t"   // R
  "%[pl] >>>= 1;\n\t"
  "%[h] = %[y] >>> 1;\n\t"
  "%[h] = %[h] + %[pl];\n\t"
  "[%[o]++] = %[h];\n\t"
  "%[pr] >>>= 1;\n\t"
  "%[h] = %[R] >>> 1;\n\t"
  "%[h] = %[h] + %[pr];\n\t"
  "[%[o]++] = %[h];\n\t"
  "[%[o]++] = %[y];\n\t"
  "[%[o]++] = %[R];\n\t"
  "%[pl] = %[y];\n\t"
  "2:\t%[pr] = %[R];\n"
  :[y]"=&d"(y),[R]"=&d"(R),[h]"=&d"(h),[pl]"+d"(pl),[pr]"+d"(pr),[b]"+a"(b),[e]"+a"(e),[o]"+a"(o),[hp]"+a"(hp)
  :[k]"d"(trim),[gl]"d"(gl),[gr]"d"(gr),[n]"a"(64):"memory","LC0","LT0","LB0");
 l=pl;r=pr;
#else
 for(int i=0;i<64;i++){
  int y=limit((buf[i]*trim)>>10,-32768,32767);
  if(!FLAT)y=(y*edge[i])>>15;hp[i]=(short)y;
  const int L=y*gl,R=y*gr;
  out[4*i]=(l>>1)+(L>>1);out[4*i+1]=(r>>1)+(R>>1);
  out[4*i+2]=l=L;out[4*i+3]=r=R;
 }
#endif
}
template<bool FLAT> static inline void outStage_q(const int*buf,const unsigned short*edge,int*out,int trim,int gl,int gr,int&l,int&r,short*hp){
#if defined(__bfin__)
 // V507: the V501 loop with its stores issued beside the 32-bit instructions. pl/pr carry the halved last samples.
 int y,R,h,pl=l>>1,pr=r>>1;const int*b=buf;const unsigned short*e=edge;int*o=out;
 if(FLAT)
 asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[y] = [%[b]++];\n\t"
  "%[y] = %[y] * %[k] (IS,NS);\n\t"
  "%[y] >>>= 10;\n\t"
  "%[y] = %[y] << 16 (S);\n\t"
  "%[y] >>>= 16;\n\t"
  "%[R] = %[y] * %[gr] (IS,NS) || W[%[hp]++] = %[y] || nop;\n\t"
  "%[y] = %[y] * %[gl] (IS,NS);\n\t"
  "%[h] = %[y] >>> 1;\n\t"
  "%[pl] = %[pl] + %[h];\n\t"
  "%[pl] = PACK(%d[h], %h[h]) || [%[o]++] = %[pl] || nop;\n\t"
  "%[h] = %[R] >>> 1;\n\t"
  "%[pr] = %[pr] + %[h];\n\t"
  "%[pr] = PACK(%d[h], %h[h]) || [%[o]++] = %[pr] || nop;\n\t"
  "[%[o]++] = %[y];\n\t"
  "2:\t[%[o]++] = %[R];\n"
  :[y]"=&d"(y),[R]"=&d"(R),[h]"=&d"(h),[pl]"+d"(pl),[pr]"+d"(pr),[b]"+a"(b),[o]"+a"(o),[hp]"+a"(hp)
  :[k]"d"(trim),[gl]"d"(gl),[gr]"d"(gr),[n]"a"(64):"memory","LC0","LT0","LB0");
 else
 asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[y] = [%[b]++];\n\t"
  "%[y] = %[y] * %[k] (IS,NS);\n\t"
  "%[y] >>>= 10;\n\t"
  "%[y] = %[y] << 16 (S) || %[R] = W[%[e]++] (Z) || nop;\n\t"
  "%[y] >>>= 16;\n\t"
  "%[y] = %[y] * %[R] (IS,NS);\n\t"
  "%[y] >>>= 15;\n\t"
  "%[R] = %[y] * %[gr] (IS,NS) || W[%[hp]++] = %[y] || nop;\n\t"
  "%[y] = %[y] * %[gl] (IS,NS);\n\t"
  "%[h] = %[y] >>> 1;\n\t"
  "%[pl] = %[pl] + %[h];\n\t"
  "%[pl] = PACK(%d[h], %h[h]) || [%[o]++] = %[pl] || nop;\n\t"
  "%[h] = %[R] >>> 1;\n\t"
  "%[pr] = %[pr] + %[h];\n\t"
  "%[pr] = PACK(%d[h], %h[h]) || [%[o]++] = %[pr] || nop;\n\t"
  "[%[o]++] = %[y];\n\t"
  "2:\t[%[o]++] = %[R];\n"
  :[y]"=&d"(y),[R]"=&d"(R),[h]"=&d"(h),[pl]"+d"(pl),[pr]"+d"(pr),[b]"+a"(b),[e]"+a"(e),[o]"+a"(o),[hp]"+a"(hp)
  :[k]"d"(trim),[gl]"d"(gl),[gr]"d"(gr),[n]"a"(64):"memory","LC0","LT0","LB0");
 l=out[254];r=out[255];
#else
 for(int i=0;i<64;i++){
  int y=limit((buf[i]*trim)>>10,-32768,32767);
  if(!FLAT)y=(y*edge[i])>>15;hp[i]=(short)y;
  const int L=y*gl,R=y*gr;
  out[4*i]=(l>>1)+(L>>1);out[4*i+1]=(r>>1)+(R>>1);
  out[4*i+2]=l=L;out[4*i+3]=r=R;
 }
#endif
}
template<bool FLAT> static inline void outStage(const int*buf,const unsigned short*edge,int*out,int trim,int gl,int gr,int&l,int&r,short*hp){
 if(quick>0)outStage_q<FLAT>(buf,edge,out,trim,gl,gr,l,r,hp);else outStage_old<FLAT>(buf,edge,out,trim,gl,gr,l,r,hp);
}
// Hand-written per-sample loops (zero-overhead hardware loops); each gives the same numbers as the C beside it.
// PEAK: only a settled voice looks at the layer's largest size. GAIN: the filter's output gain, folded into this pass.
template<bool PEAK,bool GAIN> static inline int noiseAdd(int*buf,const int*t,int level,int loss,int gain){
 int top=0;
#if defined(__bfin__)
 int x,g,y,acc=0;
#define NA_OPS :[x]"=&d"(x),[g]"=&d"(g),[y]"=&d"(y),[acc]"+d"(acc),[top]"+d"(top),[t]"+a"(t),[b]"+a"(buf) \
  :[level]"d"(level),[loss]"d"(loss),[n]"a"(64):"memory","LC0","LT0","LB0"
#define NA_GAIN_OPS :[x]"=&d"(x),[g]"=&d"(g),[y]"=&d"(y),[acc]"+d"(acc),[t]"+a"(t),[b]"+a"(buf) \
  :[gain]"d"(gain),[level]"d"(level),[loss]"d"(loss),[n]"a"(64):"memory","LC0","LT0","LB0"
#define NA_HEAD "LSETUP(1f,2f) LC0 = %[n];\n" "1:\t%[x] = [%[t]++];\n\t"
// both factors fit 16 bits, so the single-cycle 16x16 multiply gives the same product as the 32-bit one
#define NA_BODY "%[x] = %[x] << 16 (S);\n\t" "%[x] >>>= 16;\n\t" "%[g] = %[acc] >>> 6;\n\t" "%[g] = %[level] - %[g];\n\t" \
  "%[x] = %h[x] * %h[g] (IS);\n\t" "%[y] = [%[b]];\n\t" "%[x] >>>= 14;\n\t" "%[y] = %[y] + %[x];\n\t" "[%[b]++] = %[y];\n"
 if constexpr(PEAK)asm volatile(NA_HEAD NA_BODY "\t%[x] = ABS %[x];\n\t" "%[top] = MAX(%[top],%[x]);\n" "2:\t%[acc] = %[acc] + %[loss];\n" NA_OPS);
 else if constexpr(GAIN)asm volatile(NA_HEAD "%[x] >>= 4;\n\t" "%[x] <<= 4;\n\t" "%[x] = %[x] * %[gain] (T);\n\t" NA_BODY "2:\t%[acc] = %[acc] + %[loss];\n" NA_GAIN_OPS);
 else asm volatile(NA_HEAD NA_BODY "2:\t%[acc] = %[acc] + %[loss];\n" NA_OPS);
#undef NA_OPS
#undef NA_GAIN_OPS
#undef NA_HEAD
#undef NA_BODY
#else
 for(int i=0;i<64;i++){const int v=GAIN?mht(t[i]&~15,gain):t[i];const int c=limit(v,-32768,32767)*(level-((loss*i)>>6))>>14;const int a=c<0?-c:c;if(PEAK&&a>top)top=a;buf[i]+=c;}
#endif
 return top;
}
// The same sums with loads and stores issued beside the arithmetic (fewer instructions a sample). The saturated
// sample is taken from the upper half after << 16, so no shift back is needed.
template<bool PEAK,bool GAIN> static inline int noiseAddQ(int*buf,const int*t,int level,int loss,int gain){
 int top=0;
#if defined(__bfin__)
 int x,g,y,acc=0;
#define NQ_HEAD "LSETUP(1f,2f) LC0 = %[n];\n" "1:\t%[g] = %[acc] >>> 6 || %[x] = [%[t]++] || NOP;\n\t"
#define NQ_MID "%[x] = %[x] << 16 (S);\n\t" "%[g] = %[level] - %[g];\n\t" "%[x] = %d[x] * %h[g] (IS);\n\t" \
  "%[x] = %[x] >>> 14 || %[y] = [%[b]] || NOP;\n\t" "%[y] = %[y] + %[x];\n"
#define NQ_OUT :[x]"=&d"(x),[g]"=&d"(g),[y]"=&d"(y),[acc]"+d"(acc),[t]"+a"(t),[b]"+a"(buf)
 if constexpr(PEAK)asm volatile(NQ_HEAD NQ_MID "\t%[acc] = %[acc] + %[loss] (NS) || [%[b]++] = %[y];\n\t" "%[x] = ABS %[x];\n" "2:\t%[top] = MAX(%[top],%[x]);\n"
   NQ_OUT,[top]"+d"(top):[level]"d"(level),[loss]"d"(loss),[n]"a"(64):"memory","LC0","LT0","LB0");
 else if constexpr(GAIN)asm volatile(NQ_HEAD "%[x] >>>= 4;\n\t" "%[x] <<= 4;\n\t" "%[x] = %[x] * %[gain] (T);\n\t" NQ_MID "2:\t%[acc] = %[acc] + %[loss] (NS) || [%[b]++] = %[y];\n"
   NQ_OUT:[gain]"d"(gain),[level]"d"(level),[loss]"d"(loss),[n]"a"(64):"memory","LC0","LT0","LB0");
 else asm volatile(NQ_HEAD NQ_MID "2:\t%[acc] = %[acc] + %[loss] (NS) || [%[b]++] = %[y];\n"
   NQ_OUT:[level]"d"(level),[loss]"d"(loss),[n]"a"(64):"memory","LC0","LT0","LB0");
#undef NQ_HEAD
#undef NQ_MID
#undef NQ_OUT
#else
 top=noiseAdd<PEAK,GAIN>(buf,t,level,loss,gain);
#endif
 return top;
}
// The EQ filter. k = {e1, e2, eg, ea, em, 65535, -65535}; the multiplies are those of loop15 and loop12s.
static inline void eqRun(int*buf,const int*k,int&s1,int&s2){
#if defined(__bfin__)
 int x,v3,v1,c,h,l,eq=s1,eq2=s2;
#define EQMUL(S) "%[c] = [%[k] + " S;
 asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[c] = [%[k] + 20];\n\t"
  "%[x] = [%[b]];\n\t"
  "%[x] = MIN(%[x],%[c]);\n\t"
  "%[c] = [%[k] + 24];\n\t"
  "%[x] = MAX(%[x],%[c]);\n\t"
  "%[v3] = %[x] << 6;\n\t"
  "%[v3] = %[v3] - %[eq2];\n\t"
  "%[c] = [%[k] + 0];\n\t"
  "A1 = %d[eq] * %h[c] (M), A0 = %h[eq] * %h[c] (FU);\n\t"
  "%[h] = A1.w;\n\t"
  "%[l] = A0.w;\n\t"
  "%[h] <<= 1;\n\t"
  "%[l] >>= 15;\n\t"
  "%[v1] = %[h] + %[l];\n\t"
  "%[c] = [%[k] + 4];\n\t"
  "A1 = %d[v3] * %h[c] (M), A0 = %h[v3] * %h[c] (FU);\n\t"
  "%[h] = A1.w;\n\t"
  "%[l] = A0.w;\n\t"
  "%[h] <<= 1;\n\t"
  "%[l] >>= 15;\n\t"
  "%[v1] = %[v1] + %[h];\n\t"
  "%[v1] = %[v1] + %[l];\n\t"
  "%[c] = [%[k] + 8];\n\t"
  "A1 = %d[v1] * %h[c] (M), A0 = %h[v1] * %h[c] (FU);\n\t"
  "%[h] = A1.w;\n\t"
  "%[l] = A0.w;\n\t"
  "%[h] <<= 1;\n\t"
  "%[l] >>= 15;\n\t"
  "%[v3] = %[eq2] + %[h];\n\t"
  "%[v3] = %[v3] + %[l];\n\t"
  "%[h] = %[v1] << 1;\n\t"
  "%[eq] = %[h] - %[eq];\n\t"
  "%[h] = %[v3] << 1;\n\t"
  "%[eq2] = %[h] - %[eq2];\n\t"
  "%[c] = [%[k] + 12];\n\t"
  "%[x] *= %[c];\n\t"
  "%[x] >>>= 12;\n\t"
  "%[v1] >>>= 6;\n\t"
  "%[c] = [%[k] + 16];\n\t"
  "A1 = %h[c] * %h[v1] (M), A0 = %h[c] * %d[v1] (IS);\n\t"
  "%[h] = A0.w;\n\t"
  "%[l] = A1.w;\n\t"
  "%[h] <<= 4;\n\t"
  "%[l] >>>= 12;\n\t"
  "%[x] = %[x] + %[h];\n\t"
  "%[x] = %[x] + %[l];\n\t"
  "%[c] = [%[k] + 20];\n\t"
  "%[x] = MIN(%[x],%[c]);\n\t"
  "%[c] = [%[k] + 24];\n\t"
  "%[x] = MAX(%[x],%[c]);\n"
  "2:\t[%[b]++] = %[x];\n"
  :[x]"=&d"(x),[v3]"=&d"(v3),[v1]"=&d"(v1),[c]"=&d"(c),[h]"=&d"(h),[l]"=&d"(l),[eq]"+d"(eq),[eq2]"+d"(eq2),[b]"+a"(buf)
  :[k]"a"(k),[n]"a"(64):"memory","A0","A1","LC0","LT0","LB0");
#undef EQMUL
 s1=eq;s2=eq2;
#else
 int eq=s1,eq2=s2;
 for(int i=0;i<64;i++){
  const int y=limit(buf[i],-65535,65535);
  int v3=(y<<6)-eq2,v1=loop15(eq,k[0])+loop15(v3,k[1]),v2=eq2+loop15(v1,k[2]);
  eq=2*v1-eq;eq2=2*v2-eq2;
  buf[i]=limit(((y*k[3])>>12)+loop12s(v1>>6,k[4]),-65535,65535);
 }
 s1=eq;s2=eq2;
#endif
}
// Soft knee of the final output (V2): up to -3 dBFS (23170) a sample passes unchanged; above it the size bends towards
// full scale along R*e/(e+R), R = 9597, read from a table (step 1024). It never reaches 32767.
static constexpr short kneeBend[34]={0,925,1688,2327,2871,3339,3746,4103,4420,4701,4954,5182,5389,5577,5749,5907,6052,6186,6311,6427,6535,6636,6730,6819,6902,6980,7054,7124,7190,7253,7313,7369,7423,7423};
static inline void kneeBlock(int*buf,int trim){
 for(int i=0;i<64;i++){
  int y=(buf[i]*trim)>>10;
  const int a=y<0?-y:y;
  if(a>23170){int e=a-23170;if(e>32767)e=32767;const int n=e>>10;
   const int m=23170+kneeBend[n]+(((kneeBend[n+1]-kneeBend[n])*(e&1023))>>10);y=y<0?-m:m;}
  buf[i]=y;
 }
}
// Largest size in the block: the peak compressor only has work when this passes 16384.
static inline int blockPeak(const int*buf){
 int m=0;
#if defined(__bfin__)
 int x;
 asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[x] = [%[p]++];\n\t"
  "%[x] = ABS %[x];\n"
  "2:\t%[m] = MAX(%[m],%[x]);\n"
  :[x]"=&d"(x),[m]"+d"(m),[p]"+a"(buf):[n]"a"(64):"LC0","LT0","LB0");
#else
 for(int i=0;i<64;i++){const int a=buf[i]<0?-buf[i]:buf[i];if(a>m)m=a;}
#endif
 return m;
}
template<bool mix> static inline void levelRun_old(int*buf,const int*v,int&mem_,int alpha,int level,int loss){
#if defined(__bfin__)
 int x,g,mem=mem_,acc=0;
 if(mix)asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[x] = [%[v]++];\n\t"
  "%[g] = %[x] - %[mem];\n\t"
  "%[g] *= %[al];\n\t"
  "%[g] >>>= 14;\n\t"
  "%[mem] = %[mem] + %[g];\n\t"
  "%[x] = %[x] + %[mem];\n\t"
  "%[x] = %[x] + %[mem];\n\t"
  "%[x] = %[x] + %[mem];\n\t"
  "%[x] >>>= 2;\n\t"
  "%[g] = %[acc] >>> 6;\n\t"
  "%[g] = %[level] - %[g];\n\t"
  "%[x] *= %[g];\n\t"
  "%[x] >>>= 13;\n\t"
  "[%[b]++] = %[x];\n\t"
  "2:\t%[acc] = %[acc] + %[loss];\n"
  :[x]"=&d"(x),[g]"=&d"(g),[mem]"+d"(mem),[acc]"+d"(acc),[v]"+a"(v),[b]"+a"(buf)
  :[al]"d"(alpha),[level]"d"(level),[loss]"d"(loss),[n]"a"(64):"memory","LC0","LT0","LB0");
 else asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[x] = [%[v]++];\n\t"
  "%[g] = %[x] - %[mem];\n\t"
  "%[g] *= %[al];\n\t"
  "%[g] >>>= 14;\n\t"
  "%[mem] = %[mem] + %[g];\n\t"
  "%[g] = %[acc] >>> 6;\n\t"
  "%[g] = %[level] - %[g];\n\t"
  "%[x] *= %[g];\n\t"
  "%[x] >>>= 13;\n\t"
  "[%[b]++] = %[x];\n\t"
  "2:\t%[acc] = %[acc] + %[loss];\n"
  :[x]"=&d"(x),[g]"=&d"(g),[mem]"+d"(mem),[acc]"+d"(acc),[v]"+a"(v),[b]"+a"(buf)
  :[al]"d"(alpha),[level]"d"(level),[loss]"d"(loss),[n]"a"(64):"memory","LC0","LT0","LB0");
 mem_=mem;
#else
 int mem=mem_;
 for(int i=0;i<64;i++){
  const int x=v[i];mem+=(x-mem)*alpha>>14;
  buf[i]=(mix?((mem*3+x)>>2):x)*(level-((loss*i)>>6))>>13;
 }
 mem_=mem;
#endif
}
template<bool mix> static inline void levelRun_q(int*buf,const int*v,int&mem_,int alpha,int level,int loss){
#if defined(__bfin__)
 int x,g,mem=mem_,acc=0;
 if(mix)asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[x] = [%[v]++];\n\t"
  "%[g] = %[x] - %[mem];\n\t"
  "%[g] = %[g] * %[al] (IS,NS);\n\t"
  "%[g] >>>= 14;\n\t"
  "%[mem] = %[mem] + %[g];\n\t"
  "%[x] = %[x] + %[mem];\n\t"
  "%[x] = %[x] + %[mem];\n\t"
  "%[x] = %[x] + %[mem];\n\t"
  "%[x] >>>= 2;\n\t"
  "%[g] = %[acc] >>> 6;\n\t"
  "%[g] = %[level] - %[g];\n\t"
  "%[x] = %[x] * %[g] (IS,NS);\n\t"
  "%[x] >>>= 13;\n\t"
  "2:\t%[acc] = %[acc] + %[loss] (NS) || [%[b]++] = %[x];\n"
  :[x]"=&d"(x),[g]"=&d"(g),[mem]"+d"(mem),[acc]"+d"(acc),[v]"+a"(v),[b]"+a"(buf)
  :[al]"d"(alpha),[level]"d"(level),[loss]"d"(loss),[n]"a"(64):"memory","LC0","LT0","LB0");
 else asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[x] = [%[v]++];\n\t"
  "%[g] = %[x] - %[mem];\n\t"
  "%[g] = %[g] * %[al] (IS,NS);\n\t"
  "%[g] >>>= 14;\n\t"
  "%[mem] = %[mem] + %[g];\n\t"
  "%[g] = %[acc] >>> 6;\n\t"
  "%[g] = %[level] - %[g];\n\t"
  "%[x] = %[x] * %[g] (IS,NS);\n\t"
  "%[x] >>>= 13;\n\t"
  "2:\t%[acc] = %[acc] + %[loss] (NS) || [%[b]++] = %[x];\n"
  :[x]"=&d"(x),[g]"=&d"(g),[mem]"+d"(mem),[acc]"+d"(acc),[v]"+a"(v),[b]"+a"(buf)
  :[al]"d"(alpha),[level]"d"(level),[loss]"d"(loss),[n]"a"(64):"memory","LC0","LT0","LB0");
 mem_=mem;
#else
 int mem=mem_;
 for(int i=0;i<64;i++){
  const int x=v[i];mem+=(x-mem)*alpha>>14;
  buf[i]=(mix?((mem*3+x)>>2):x)*(level-((loss*i)>>6))>>13;
 }
 mem_=mem;
#endif
}
template<bool mix> static inline void levelRun(int*buf,const int*v,int&mem_,int alpha,int level,int loss){
 if(quick>0)levelRun_q<mix>(buf,v,mem_,alpha,level,loss);else levelRun_old<mix>(buf,v,mem_,alpha,level,loss);
}
// V471: levelRun<false> with the scaling in front: x = ((v >> 14 if PRE) * k) >> 8, then the same steps.
template<bool PRE> static __attribute__((noinline)) void levelRunK_old(int*buf,const int*v,int k,int&mem_,int alpha,int level,int loss){
#if defined(__bfin__)
 int x,g,mem=mem_,acc=0;
 #define DX_BODY "%[g] = %[x] - %[mem];\n\t" "%[g] *= %[al];\n\t" "%[g] >>>= 14;\n\t" "%[mem] = %[mem] + %[g];\n\t" \
  "%[g] = %[acc] >>> 6;\n\t" "%[g] = %[level] - %[g];\n\t" "%[x] *= %[g];\n\t" "%[x] >>>= 13;\n\t" "[%[b]++] = %[x];\n\t" "2:\t%[acc] = %[acc] + %[loss];\n"
 #define DX_OPS :[x]"=&d"(x),[g]"=&d"(g),[mem]"+d"(mem),[acc]"+d"(acc),[v]"+a"(v),[b]"+a"(buf) \
  :[k]"d"(k),[al]"d"(alpha),[level]"d"(level),[loss]"d"(loss),[n]"a"(64):"memory","LC0","LT0","LB0"
 if(PRE)asm volatile("LSETUP(1f,2f) LC0 = %[n];\n" "1:\t%[x] = [%[v]++];\n\t" "%[x] >>>= 14;\n\t" "%[x] *= %[k];\n\t" "%[x] >>>= 8;\n\t" DX_BODY DX_OPS);
 else asm volatile("LSETUP(1f,2f) LC0 = %[n];\n" "1:\t%[x] = [%[v]++];\n\t" "%[x] *= %[k];\n\t" "%[x] >>>= 8;\n\t" DX_BODY DX_OPS);
 #undef DX_BODY
 #undef DX_OPS
 mem_=mem;
#else
 int mem=mem_;
 for(int i=0;i<64;i++){
  const int x=((PRE?v[i]>>14:v[i])*k)>>8;mem+=(x-mem)*alpha>>14;
  buf[i]=x*(level-((loss*i)>>6))>>13;
 }
 mem_=mem;
#endif
}
template<bool PRE> static __attribute__((noinline)) void levelRunK_q(int*buf,const int*v,int k,int&mem_,int alpha,int level,int loss){
#if defined(__bfin__)
 int x,g,mem=mem_,acc=0;
 #define DX_BODY "%[g] = %[x] - %[mem];\n\t" "%[g] = %[g] * %[al] (IS,NS);\n\t" "%[g] >>>= 14;\n\t" "%[mem] = %[mem] + %[g];\n\t" \
  "%[g] = %[acc] >>> 6;\n\t" "%[g] = %[level] - %[g];\n\t" "%[x] = %[x] * %[g] (IS,NS);\n\t" "%[x] >>>= 13;\n\t" "2:\t%[acc] = %[acc] + %[loss] (NS) || [%[b]++] = %[x];\n"
 #define DX_OPS :[x]"=&d"(x),[g]"=&d"(g),[mem]"+d"(mem),[acc]"+d"(acc),[v]"+a"(v),[b]"+a"(buf) \
  :[k]"d"(k),[al]"d"(alpha),[level]"d"(level),[loss]"d"(loss),[n]"a"(64):"memory","LC0","LT0","LB0"
 if(PRE)asm volatile("LSETUP(1f,2f) LC0 = %[n];\n" "1:\t%[x] = [%[v]++];\n\t" "%[x] >>>= 14;\n\t" "%[x] = %[x] * %[k] (IS,NS);\n\t" "%[x] >>>= 8;\n\t" DX_BODY DX_OPS);
 else asm volatile("LSETUP(1f,2f) LC0 = %[n];\n" "1:\t%[x] = [%[v]++];\n\t" "%[x] = %[x] * %[k] (IS,NS);\n\t" "%[x] >>>= 8;\n\t" DX_BODY DX_OPS);
 #undef DX_BODY
 #undef DX_OPS
 mem_=mem;
#else
 int mem=mem_;
 for(int i=0;i<64;i++){
  const int x=((PRE?v[i]>>14:v[i])*k)>>8;mem+=(x-mem)*alpha>>14;
  buf[i]=x*(level-((loss*i)>>6))>>13;
 }
 mem_=mem;
#endif
}
template<bool PRE> static inline void levelRunK(int*buf,const int*v,int k,int&mem_,int alpha,int level,int loss){
 if(quick>0)levelRunK_q<PRE>(buf,v,k,mem_,alpha,level,loss);else levelRunK_old<PRE>(buf,v,k,mem_,alpha,level,loss);
}
// V472: the 32x32 multiply of the BF707 ("Blackfin+") gives the top half of the product in one instruction.
// With the coefficient shifted up to meet it, it is the same floor((s*c)>>n) the old six-instruction sequences gave.
static inline int mhm(int s,unsigned cu){ // floor(s*cu / 2^32), s signed, cu unsigned
#if defined(__bfin__)
 int r;asm("%0 = %1 * %2 (M,T);":"=d"(r):"d"(s),"d"(cu));return r;
#else
 return int(((long long)s*(long long)cu)>>32);
#endif
}
static inline int mht(int a,int b){ // floor(a*b / 2^31), both signed
#if defined(__bfin__)
 int r;asm("%0 = %1 * %2 (T);":"=d"(r):"d"(a),"d"(b));return r;
#else
 return int(((long long)a*(long long)b)>>31);
#endif
}
static int m32;// 0 not checked yet, 1 the processor gives the expected numbers, -1 it does not (old loops stay)
static inline void clear16(int*p){
#if defined(__bfin__)
 int n=16;asm volatile("LSETUP(1f,1f) LC0 = %[n];\n1:\t[%[p]++] = %[z];\n":[p]"+a"(p):[z]"d"(0),[n]"a"(n):"memory","LC0","LT0","LB0");
#else
 for(int i=0;i<16;i++)p[i]=0;
#endif
}
static inline int div87(int n,int st){return st==8?n/8:divk<7>(n);} // st is 7 or 8
static inline int div14161(unsigned n){return m32>0?mhm(int(n),2484596575u)>>13:int(n/14161u);} // n < 2^31
static inline int pitchQ8(unsigned inv,unsigned inc){return m32>0&&inv<0x80000000u?int(mhm(int(inv),inc)):int((((unsigned long long)inc<<8)*inv)>>40);}
static __attribute__((noinline)) void sqFast(int*b,const int*c,int&z1,int&z2,bool hp){
 int s1=z1,s2=z2;
#if defined(__bfin__)
 int x,v1,d;const unsigned a1=(unsigned)c[0]<<18,a2=(unsigned)c[1]<<18,a3=(unsigned)c[2]<<18;const unsigned ku=(unsigned)c[3]<<17;
 #define DX_SQ "1:\t%[x] = [%[b]];\n\t" "%[x] = %[x] - %[s2];\n\t" "%[v1] = %[s1] * %[a1] (M,T);\n\t" "%[d] = %[x] * %[a2] (M,T);\n\t" \
  "%[x] = %[x] * %[a3] (M,T);\n\t" "%[v1] = %[v1] + %[d];\n\t" "%[d] = %[s1] * %[a2] (M,T);\n\t" "%[v1] <<= 1;\n\t" "%[d] = %[d] + %[x];\n\t" \
  "%[s1] = %[v1] - %[s1];\n\t" "%[d] = %[s2] + %[d];\n\t" "%[x] = %[d] << 1;\n\t" "%[s2] = %[x] - %[s2];\n\t"
 if(hp)asm volatile("LSETUP(1f,2f) LC0 = %[n];\n" DX_SQ
   "%[x] = [%[k]];\n\t" "%[v1] = %[v1] * %[x] (M,T);\n\t" "%[x] = [%[b]];\n\t" "%[x] = %[x] - %[v1];\n\t" "%[x] = %[x] - %[d];\n" "2:\t[%[b]++] = %[x];\n"
   :[s1]"+d"(s1),[s2]"+d"(s2),[x]"=&d"(x),[v1]"=&d"(v1),[d]"=&d"(d),[b]"+a"(b)
   :[a1]"d"(a1),[a2]"d"(a2),[a3]"d"(a3),[k]"a"(&ku),[n]"a"(64):"memory","LC0","LT0","LB0");
 else asm volatile("LSETUP(1f,2f) LC0 = %[n];\n" DX_SQ "2:\t[%[b]++] = %[d];\n"
   :[s1]"+d"(s1),[s2]"+d"(s2),[x]"=&d"(x),[v1]"=&d"(v1),[d]"=&d"(d),[b]"+a"(b)
   :[a1]"d"(a1),[a2]"d"(a2),[a3]"d"(a3),[n]"a"(64):"memory","LC0","LT0","LB0");
 #undef DX_SQ
#else
 const unsigned a1=(unsigned)c[0]<<18,a2=(unsigned)c[1]<<18,a3=(unsigned)c[2]<<18,ku=(unsigned)c[3]<<17;
 for(int i=0;i<64;i++){
  const int x=b[i],v3=x-s2,v1=mhm(s1,a1)+mhm(v3,a2),v2=s2+mhm(s1,a2)+mhm(v3,a3);
  s1=2*v1-s1;s2=2*v2-s2;b[i]=hp?x-mhm(2*v1,ku)-v2:v2;
 }
#endif
 z1=s1;z2=s2;
}
// k = {e1<<16, e2<<16, eg<<16, ea, em<<16, 65535, -65535}
static __attribute__((noinline)) void eqFast_old(int*buf,const int*k,int&s1,int&s2){
#if defined(__bfin__)
 int x,v3,v1,c,t,eq=s1,eq2=s2;
 asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[c] = [%[k] + 20];\n\t" "%[x] = [%[b]];\n\t" "%[x] = MIN(%[x],%[c]);\n\t" "%[c] = [%[k] + 24];\n\t" "%[x] = MAX(%[x],%[c]);\n\t"
  "%[v3] = %[x] << 6;\n\t" "%[v3] = %[v3] - %[eq2];\n\t"
  "%[t] = %[eq] << 1;\n\t" "%[c] = [%[k] + 0];\n\t" "%[v1] = %[t] * %[c] (M,T);\n\t"
  "%[t] = %[v3] << 1;\n\t" "%[c] = [%[k] + 4];\n\t" "%[t] = %[t] * %[c] (M,T);\n\t" "%[v1] = %[v1] + %[t];\n\t"
  "%[t] = %[v1] << 1;\n\t" "%[c] = [%[k] + 8];\n\t" "%[v3] = %[t] * %[c] (M,T);\n\t" "%[eq] = %[t] - %[eq];\n\t" "%[v3] = %[eq2] + %[v3];\n\t"
  "%[t] = %[v3] << 1;\n\t" "%[eq2] = %[t] - %[eq2];\n\t"
  "%[c] = [%[k] + 12];\n\t" "%[x] *= %[c];\n\t" "%[x] >>>= 12;\n\t"
  "%[v1] >>>= 6;\n\t" "%[v1] <<= 3;\n\t" "%[c] = [%[k] + 16];\n\t" "%[v1] = %[v1] * %[c] (T);\n\t" "%[x] = %[x] + %[v1];\n\t"
  "%[c] = [%[k] + 20];\n\t" "%[x] = MIN(%[x],%[c]);\n\t" "%[c] = [%[k] + 24];\n\t" "%[x] = MAX(%[x],%[c]);\n"
  "2:\t[%[b]++] = %[x];\n"
  :[x]"=&d"(x),[v3]"=&d"(v3),[v1]"=&d"(v1),[c]"=&d"(c),[t]"=&d"(t),[eq]"+d"(eq),[eq2]"+d"(eq2),[b]"+a"(buf)
  :[k]"a"(k),[n]"a"(64):"memory","LC0","LT0","LB0");
 s1=eq;s2=eq2;
#else
 int eq=s1,eq2=s2;
 for(int i=0;i<64;i++){
  const int y=limit(buf[i],-65535,65535);
  const int v3=(y<<6)-eq2,v1=mhm(eq*2,k[0])+mhm(v3*2,k[1]),v2=eq2+mhm(v1*2,k[2]);
  eq=2*v1-eq;eq2=2*v2-eq2;
  buf[i]=limit(((y*k[3])>>12)+mht((v1>>6)<<3,k[4]),-65535,65535);
 }
 s1=eq;s2=eq2;
#endif
}
static __attribute__((noinline)) void eqFast_q(int*buf,const int*k,int&s1,int&s2){
#if defined(__bfin__)
 int x,v3,v1,c,t,eq=s1,eq2=s2;
 asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[c] = [%[k] + 20];\n\t" "%[x] = [%[b]];\n\t" "%[x] = MIN(%[x],%[c]) || %[c] = [%[k] + 24] || nop;\n\t" "%[x] = MAX(%[x],%[c]);\n\t"
  "%[v3] = %[x] << 6;\n\t" "%[v3] = %[v3] - %[eq2] (NS) || %[c] = [%[k] + 0] || nop;\n\t"
  "%[t] = %[eq] << 1;\n\t" "%[v1] = %[t] * %[c] (M,T) || %[c] = [%[k] + 4] || nop;\n\t"
  "%[t] = %[v3] << 1;\n\t" "%[t] = %[t] * %[c] (M,T) || %[c] = [%[k] + 8] || nop;\n\t" "%[v1] = %[v1] + %[t];\n\t"
  "%[t] = %[v1] << 1;\n\t" "%[v3] = %[t] * %[c] (M,T) || %[c] = [%[k] + 12] || nop;\n\t" "%[eq] = %[t] - %[eq];\n\t" "%[v3] = %[eq2] + %[v3];\n\t"
  "%[t] = %[v3] << 1;\n\t" "%[eq2] = %[t] - %[eq2];\n\t"
  "%[x] = %[x] * %[c] (IS,NS) || %[c] = [%[k] + 16] || nop;\n\t" "%[x] >>>= 12;\n\t"
  "%[v1] >>>= 6;\n\t" "%[v1] <<= 3;\n\t" "%[v1] = %[v1] * %[c] (T) || %[c] = [%[k] + 20] || nop;\n\t" "%[x] = %[x] + %[v1];\n\t"
  "%[x] = MIN(%[x],%[c]) || %[c] = [%[k] + 24] || nop;\n\t" "%[x] = MAX(%[x],%[c]);\n"
  "2:\t[%[b]++] = %[x];\n"
  :[x]"=&d"(x),[v3]"=&d"(v3),[v1]"=&d"(v1),[c]"=&d"(c),[t]"=&d"(t),[eq]"+d"(eq),[eq2]"+d"(eq2),[b]"+a"(buf)
  :[k]"a"(k),[n]"a"(64):"memory","LC0","LT0","LB0");
 s1=eq;s2=eq2;
#else
 int eq=s1,eq2=s2;
 for(int i=0;i<64;i++){
  const int y=limit(buf[i],-65535,65535);
  const int v3=(y<<6)-eq2,v1=mhm(eq*2,k[0])+mhm(v3*2,k[1]),v2=eq2+mhm(v1*2,k[2]);
  eq=2*v1-eq;eq2=2*v2-eq2;
  buf[i]=limit(((y*k[3])>>12)+mht((v1>>6)<<3,k[4]),-65535,65535);
 }
 s1=eq;s2=eq2;
#endif
}
static inline void eqFast(int*buf,const int*k,int&s1,int&s2){
 if(quick>0)eqFast_q(buf,k,s1,s2);else eqFast_old(buf,k,s1,s2);
}
// The smoothing filter and levelRun<true> in one pass (they were two passes over the same 64 samples).
// g = level - ((loss*i)>>6) is carried as (level*64+63 - loss*i)>>6: the same number.
static __attribute__((noinline)) void smoothLevel_old(int*buf,const int*v,int&f_,int smooth,int&mem_,int alpha,int level,int loss){
 int f=f_,mem=mem_,acc=level*64+63;
#if defined(__bfin__)
 int x,g;
 asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[x] = [%[v]++];\n\t"
  "%[g] = %[x] - %[f];\n\t" "%[g] *= %[sm];\n\t" "%[g] >>>= 15;\n\t" "%[f] = %[f] + %[g];\n\t"
  "%[g] = %[f] - %[mem];\n\t" "%[g] *= %[al];\n\t" "%[g] >>>= 14;\n\t" "%[mem] = %[mem] + %[g];\n\t"
  "%[x] = %[f] + %[mem];\n\t" "%[x] = %[x] + %[mem];\n\t" "%[x] = %[x] + %[mem];\n\t" "%[x] >>>= 2;\n\t"
  "%[g] = %[acc] >>> 6;\n\t" "%[acc] = %[acc] - %[loss];\n\t" "%[x] *= %[g];\n\t" "%[x] >>>= 13;\n"
  "2:\t[%[b]++] = %[x];\n"
  :[x]"=&d"(x),[g]"=&d"(g),[f]"+d"(f),[mem]"+d"(mem),[acc]"+d"(acc),[v]"+a"(v),[b]"+a"(buf)
  :[sm]"d"(smooth),[al]"d"(alpha),[loss]"d"(loss),[n]"a"(64):"memory","LC0","LT0","LB0");
#else
 for(int i=0;i<64;i++){f+=((v[i]-f)*smooth)>>15;mem+=(f-mem)*alpha>>14;buf[i]=((mem*3+f)>>2)*(acc>>6)>>13;acc-=loss;}
#endif
 f_=f;mem_=mem;
}
static __attribute__((noinline)) void smoothLevel_q(int*buf,const int*v,int&f_,int smooth,int&mem_,int alpha,int level,int loss){
 int f=f_,mem=mem_,acc=level*64+63;
#if defined(__bfin__)
 int x,g;
 asm volatile(
  "LSETUP(1f,2f) LC0 = %[n];\n"
  "1:\t%[x] = [%[v]++];\n\t"
  "%[g] = %[x] - %[f];\n\t" "%[g] = %[g] * %[sm] (IS,NS);\n\t" "%[g] >>>= 15;\n\t" "%[f] = %[f] + %[g];\n\t"
  "%[g] = %[f] - %[mem];\n\t" "%[g] = %[g] * %[al] (IS,NS);\n\t" "%[g] >>>= 14;\n\t" "%[mem] = %[mem] + %[g];\n\t"
  "%[x] = %[f] + %[mem];\n\t" "%[x] = %[x] + %[mem];\n\t" "%[x] = %[x] + %[mem];\n\t" "%[x] >>>= 2;\n\t"
  "%[g] = %[acc] >>> 6;\n\t" "%[x] = %[x] * %[g] (IS,NS);\n\t" "%[x] >>>= 13;\n"
  "2:\t%[acc] = %[acc] - %[loss] (NS) || [%[b]++] = %[x];\n"
  :[x]"=&d"(x),[g]"=&d"(g),[f]"+d"(f),[mem]"+d"(mem),[acc]"+d"(acc),[v]"+a"(v),[b]"+a"(buf)
  :[sm]"d"(smooth),[al]"d"(alpha),[loss]"d"(loss),[n]"a"(64):"memory","LC0","LT0","LB0");
#else
 for(int i=0;i<64;i++){f+=((v[i]-f)*smooth)>>15;mem+=(f-mem)*alpha>>14;buf[i]=((mem*3+f)>>2)*(acc>>6)>>13;acc-=loss;}
#endif
 f_=f;mem_=mem;
}
static inline void smoothLevel(int*buf,const int*v,int&f_,int smooth,int&mem_,int alpha,int level,int loss){
 if(quick>0)smoothLevel_q(buf,v,f_,smooth,mem_,alpha,level,loss);else smoothLevel_old(buf,v,f_,smooth,mem_,alpha,level,loss);
}
// Once, at the first note: the new multiplies against plain 64-bit C. If one number differs, the old loops are used.
// DIST type 1 over a block, same numbers as the C loop: c25 is c2*25 (one multiply instead of two)
template<bool CLAMP> static __attribute__((noinline)) void drive1_old(int*buf,int c2,int dsc,int dcomp){
 for(int i=0;i<64;i++){
  int y=buf[i];if(CLAMP)y=limit(y,-65535,65535);
  const int xs=y>>2,sq=(xs*xs)>>11;
  y+=(sq*c2*25)>>10;
  y+=y*dsc>>6;
  buf[i]=(y*dcomp)>>8;
 }
}
template<bool CLAMP> static __attribute__((noinline)) void drive1_q(int*buf,int c2,int dsc,int dcomp){
#if defined(__bfin__)
 int x,t;const int c25=c2*25;
#define D1_BODY "%[t] = %[x] >>> 2;\n\t" "%[t] *= %[t];\n\t" "%[t] >>>= 11;\n\t" "%[t] *= %[c25];\n\t" "%[t] >>>= 10;\n\t" \
  "%[x] = %[x] + %[t];\n\t" "%[t] = %[x];\n\t" "%[t] *= %[dsc];\n\t" "%[t] >>>= 6;\n\t" "%[x] = %[x] + %[t];\n\t" \
  "%[x] *= %[dc];\n\t" "%[x] >>>= 8;\n" "2:\t[%[b]++] = %[x];\n"
 if constexpr(CLAMP)asm volatile("LSETUP(1f,2f) LC0 = %[n];\n" "1:\t%[x] = [%[b]];\n\t" "%[x] = MIN(%[x],%[hi]);\n\t" "%[x] = MAX(%[x],%[lo]);\n\t" D1_BODY
  :[x]"=&d"(x),[t]"=&d"(t),[b]"+a"(buf):[c25]"d"(c25),[dsc]"d"(dsc),[dc]"d"(dcomp),[hi]"d"(65535),[lo]"d"(-65535),[n]"a"(64):"memory","LC0","LT0","LB0");
 else asm volatile("LSETUP(1f,2f) LC0 = %[n];\n" "1:\t%[x] = [%[b]];\n\t" D1_BODY
  :[x]"=&d"(x),[t]"=&d"(t),[b]"+a"(buf):[c25]"d"(c25),[dsc]"d"(dsc),[dc]"d"(dcomp),[n]"a"(64):"memory","LC0","LT0","LB0");
#undef D1_BODY
#else
 drive1_old<CLAMP>(buf,c2,dsc,dcomp);
#endif
}
// Raw noise for one block: r = r*1664525 + 1013904223, t[i] = r >> SH
template<int SH> static __attribute__((noinline)) unsigned noiseFill_old(int*t,unsigned r){
 for(int i=0;i<64;i++){r=r*1664525u+1013904223u;t[i]=int(r)>>SH;}
 return r;
}
template<int SH> static __attribute__((noinline)) unsigned noiseFill_q(int*t,unsigned r){
#if defined(__bfin__)
 int x;
 asm volatile("LSETUP(1f,2f) LC0 = %[n];\n" "1:\t%[r] *= %[m];\n\t" "%[r] = %[r] + %[c];\n\t" "%[x] = %[r] >>> %[sh];\n" "2:\t[%[p]++] = %[x];\n"
  :[r]"+d"(r),[x]"=&d"(x),[p]"+a"(t):[m]"d"(1664525u),[c]"d"(1013904223u),[sh]"n"(SH),[n]"a"(64):"memory","LC0","LT0","LB0");
 return r;
#else
 return noiseFill_old<SH>(t,r);
#endif
}
// Click shaping: a one-pole smoother with some of the difference added back ("air")
static __attribute__((noinline)) int clickShape_old(int*tmp,int smooth,int alpha,int air){
 for(int i=0;i<64;i++){const int x=tmp[i];smooth+=((x-smooth)*alpha)>>8;tmp[i]=smooth+(((x-smooth)*air)>>8);}
 return smooth;
}
static __attribute__((noinline)) int clickShape_q(int*tmp,int smooth,int alpha,int air){
#if defined(__bfin__)
 int x,t;
 asm volatile("LSETUP(1f,2f) LC0 = %[n];\n" "1:\t%[x] = [%[p]];\n\t" "%[t] = %[x] - %[s];\n\t" "%[t] *= %[al];\n\t" "%[t] >>>= 8;\n\t" "%[s] = %[s] + %[t];\n\t"
  "%[t] = %[x] - %[s];\n\t" "%[t] *= %[air];\n\t" "%[t] >>>= 8;\n\t" "%[t] = %[t] + %[s];\n" "2:\t[%[p]++] = %[t];\n"
  :[x]"=&d"(x),[t]"=&d"(t),[s]"+d"(smooth),[p]"+a"(tmp):[al]"d"(alpha),[air]"d"(air),[n]"a"(64):"memory","LC0","LT0","LB0");
 return smooth;
#else
 return clickShape_old(tmp,smooth,alpha,air);
#endif
}
// Clip a block to +-65535
static __attribute__((noinline)) void clip16_old(int*buf){for(int i=0;i<64;i++)buf[i]=limit(buf[i],-65535,65535);}
static __attribute__((noinline)) void clip16_q(int*buf){
#if defined(__bfin__)
 int x;
 asm volatile("LSETUP(1f,2f) LC0 = %[n];\n" "1:\t%[x] = [%[p]];\n\t" "%[x] = MIN(%[x],%[hi]);\n\t" "%[x] = MAX(%[x],%[lo]);\n" "2:\t[%[p]++] = %[x];\n"
  :[x]"=&d"(x),[p]"+a"(buf):[hi]"d"(65535),[lo]"d"(-65535),[n]"a"(64):"memory","LC0","LT0","LB0");
#else
 clip16_old(buf);
#endif
}
static __attribute__((noinline)) void m32Check(){
 m32=1;unsigned r=0x2468ace1u;
 for(int i=0;i<256;i++){
  r=r*1664525u+1013904223u;const int s=(int)r>>(i&7);
  r=r*1664525u+1013904223u;const unsigned cu=(i<4)?(i&1?0xffffffffu:0u):r;const int cs=(int)cu;
  if(mhm(s,cu)!=(int)(((long long)s*(long long)(unsigned long long)cu)>>32))m32=-1;
  if(cs!=(int)0x80000000&&mht(s>>1,cs)!=(int)(((long long)(s>>1)*cs)>>31))m32=-1;
 }
}
// V501: every one-step-multiply loop against the loop it replaces, on the unit itself (the acc2k lesson: a loop that was
// right in the emulator gave other samples on the hardware). One loop per voice block, so no block pays for all of them.
// Working buffers of a voice block, off the stack (open-field: 1 KiB a render call). Renders never run two at once.
struct VoiceScratch{PartialSum ps;int bankTmp[64],vTmp[64],noise[64],click[64],dI[16],mS[16],dA[16],dP[16];unsigned dR[16],mI[16];};
static VoiceScratch scr;
// The page stays on the last key pressed by hand. The input function knows which drum key each press is (keyPad, read
// from the unit's own keys with the V5 test pack), so a press picks the key itself; the note that follows it is matched
// by that key, never by whichever sound comes first. Until a press has been seen, every note moves the page.
static volatile unsigned pressAt[24],handSeen[slots];
static volatile unsigned char seqHits[slots][24];
static constexpr unsigned handWindow=60000000u; // 150 ms of the processor's clock
static int keyPad(int raw){ // the drum key (0 leftmost to 23) of the unit's key number, -1 for every other button
 static constexpr unsigned char num[24]={39,13,40,14,41,15,42,28,32,29,22,30,31,23,48,24,49,25,50,51,26,52,27,53};
 for(int k=0;k<24;k++)if(num[k]==raw)return k;
 return -1;
}
struct QBuf{int a[256],b[256],in[64];short ha[64],hb[64];unsigned short edge[64];};
static QBuf qAudio;
static constexpr int qCases=22;
static bool quickCase(int which,unsigned seed,QBuf&q){
 unsigned r=0x5a17c0deu^(seed*0x9e3779b9u);
 auto next=[&r]{r=r*1664525u+1013904223u;return r;};
 const int sh=12+(seed&3)*2; // sample sizes from ordinary to far past full scale
 for(int i=0;i<64;i++){q.in[i]=(int)next()>>sh;q.edge[i]=(unsigned short)(next()>>17);q.ha[i]=q.hb[i]=0;}
 for(int i=0;i<256;i++)q.a[i]=q.b[i]=(int)next()>>14;
 const unsigned p=next(),inc=next()>>5,glide=next()>>20,idx=next()>>12;
 const int A=(int)(next()>>7),ramp=(int)(next()>>24)-128,alpha=256+(int)(next()&16127),level=(int)(next()%32000),loss=(level*(int)(next()&255))>>8;
 const int gl=(int)(next()>>16),gr=(int)(next()>>16),trim=1613+(int)(next()%5300),sm=3072+(int)(next()%29696),m0=(int)next()>>16,f0=(int)next()>>16;
 int m1=m0,m2=m0,f1=f0,f2=f0,l1=m0<<8,l2=m0<<8,r1=f0<<8,r2=f0<<8;
 const int k[7]={(int)((next()>>18)<<16),(int)((next()>>18)<<16),(int)((next()>>18)<<16),(int)(next()&4095),(int)((unsigned)((int)next()>>17)<<16),65535,-65535};
#define QC(oc,nc) {oc;asm volatile("":::"memory");nc;asm volatile("":::"memory");}
 switch(which){
  case 0:QC(fmOne_old(q.a,p,p*3u,inc,inc*2u,idx),fmOne_q(q.b,p,p*3u,inc,inc*2u,idx))break;
  case 1:QC(acc1k_old(q.a,p,inc,A),acc1k_q(q.b,p,inc,A))break;
  case 2:QC(acc1p_old<false>(q.a,p,inc,glide,A,ramp),acc1p_q<false>(q.b,p,inc,glide,A,ramp))break;
  case 3:QC(acc1p_old<true>(q.a,p,inc,glide,A,ramp),acc1p_q<true>(q.b,p,inc,glide,A,ramp))break;
  case 4:QC(outStage_old<true>(q.in,q.edge,q.a,trim,gl,gr,l1,r1,q.ha),outStage_q<true>(q.in,q.edge,q.b,trim,gl,gr,l2,r2,q.hb))break;
  case 5:QC(outStage_old<false>(q.in,q.edge,q.a,trim,gl,gr,l1,r1,q.ha),outStage_q<false>(q.in,q.edge,q.b,trim,gl,gr,l2,r2,q.hb))break;
  case 6:QC(levelRun_old<true>(q.a,q.in,m1,alpha,level,loss),levelRun_q<true>(q.b,q.in,m2,alpha,level,loss))break;
  case 7:QC(levelRunK_old<false>(q.a,q.in,181,m1,alpha,level,loss),levelRunK_q<false>(q.b,q.in,181,m2,alpha,level,loss))break;
  case 8:QC(levelRunK_old<true>(q.a,q.in,181,m1,alpha,level,loss),levelRunK_q<true>(q.b,q.in,181,m2,alpha,level,loss))break;
  case 9:for(int i=0;i<64;i++)q.a[i]=q.b[i]=q.in[i];
   QC(eqFast_old(q.a,k,m1,f1),eqFast_q(q.b,k,m2,f2))break;
  case 11:case 12:{for(int i=0;i<64;i++)q.a[i]=q.b[i]=q.in[i];
   int x[2]={m0<<6,f0<<6},y[2]={m0<<6,f0<<6};const int c1=(int)(next()>>16),c2=(int)(next()>>16),c3=(int)(next()>>16),c4=(int)(next()>>16);
   if(which==11){QC(nzRun_old<0>(q.a,x,c1,c2,c3,c4),nzRun<0>(q.b,y,c1,c2,c3,c4))}else{QC(nzRun_old<1>(q.a,x,c1,c2,c3,c4),nzRun<1>(q.b,y,c1,c2,c3,c4))}
   m1=x[0];f1=x[1];m2=y[0];f2=y[1];}break;
  case 13:case 14:{for(int i=0;i<64;i++)q.a[i]=q.b[i]=q.in[i];
   const int c2=(int)(next()&255),dsc=(int)(next()&255),dc=(int)(next()&511);
   if(which==13){QC(drive1_old<true>(q.a,c2,dsc,dc),drive1_q<true>(q.b,c2,dsc,dc))}else{QC(drive1_old<false>(q.a,c2,dsc,dc),drive1_q<false>(q.b,c2,dsc,dc))}}break;
  case 15:{for(int i=0;i<64;i++)q.a[i]=q.b[i]=q.in[i];
   const unsigned da=next();const int st=(int)(next()>>20)-2048;
   QC(halfOne_old(q.a,p,inc,da,A,st),halfOne_q(q.b,p,inc,da,A,st))}break;
  case 16:{const unsigned r=next();unsigned a,b;
   if((seed/19)&1){QC(a=noiseFill_old<12>(q.a,r),b=noiseFill_q<12>(q.b,r))}else{QC(a=noiseFill_old<18>(q.a,r),b=noiseFill_q<18>(q.b,r))}l1=a;l2=b;}break;
  case 17:{for(int i=0;i<64;i++)q.a[i]=q.b[i]=q.in[i];
   const int s0=(int)next()>>16,al=(int)(next()&255)+1,air=(int)(next()&255)-64;int a,b;
   QC(a=clickShape_old(q.a,s0,al,air),b=clickShape_q(q.b,s0,al,air))l1=a;l2=b;}break;
  case 18:{for(int i=0;i<64;i++)q.a[i]=q.b[i]=q.in[i];QC(clip16_old(q.a),clip16_q(q.b))}break;
  case 19:case 20:case 21:{int(&t)[64]=scr.noise;for(int i=0;i<64;i++){t[i]=(int)next()>>(seed&7);q.a[i]=q.b[i]=q.in[i];}
   const int lv=(int)(next()%32001),ls=(lv*(int)(next()&255))>>8,gn=(int)next()>>(seed&3);int a=0,b=0;
   if(which==19){QC(a=(noiseAdd<true,false>(q.a,t,lv,ls,0)),b=(noiseAddQ<true,false>(q.b,t,lv,ls,0)))}
   else if(which==20){QC((noiseAdd<false,true>(q.a,t,lv,ls,gn)),(noiseAddQ<false,true>(q.b,t,lv,ls,gn)))}
   else{QC((noiseAdd<false,false>(q.a,t,lv,ls,0)),(noiseAddQ<false,false>(q.b,t,lv,ls,0)))}
   l1=a;l2=b;}break;
  default:QC(smoothLevel_old(q.a,q.in,f1,sm,m1,alpha,level,loss),smoothLevel_q(q.b,q.in,f2,sm,m2,alpha,level,loss))break;
 }
#undef QC
 unsigned diff=(unsigned)((m1^m2)|(f1^f2)|(l1^l2)|(r1^r2));
 for(int i=0;i<256;i++)diff|=(unsigned)(q.a[i]^q.b[i]);
 for(int i=0;i<64;i++)diff|=(unsigned)(q.ha[i]^q.hb[i]);
 return !diff;
}
static volatile int quickCaseLast;
static void quickStep(){ // called once a voice block until decided
 static int step;
 if(!quickCase(step%qCases,step,qAudio))quick=-1;
 else if(++step>=4*qCases)quick=1;
 if(quick)quickCaseLast=step%qCases; // the frame function logs it: audio code may not log
}
static void runVoice(const Op1fDrumVoiceBlock* block) {
  if(!m32)m32Check();
 if(!quick)quickStep();
 auto& v=*static_cast<B2*>(block->state);
 unsigned slot=block->slot;
 int* p=v.p;
 int oldFade=limit(v.stop,0,6);
 if(block->frames!=128){for(unsigned i=0;i<2*block->frames;i++)block->out[i]=0;return;}
 if((block->events&OP1F_VOICE_FRESH)&&!(block->events&OP1F_VOICE_BEGINS))binghi_reset(0,0,&v);
 if(block->events&OP1F_VOICE_BEGINS){
  v.held=v.repeats=0;v.pending=1; v.prior=block->step;v.nextVelocity=limit(block->velocity>>24,1,127);
 // Use the pitch-settling block to finish the actual old waveform.
 if(!(v.tone|v.noise|v.click)){
  v.left=v.right=0;
  for(unsigned i=0;i<256;i++)block->out[i]=0;
  return;
 }
 v.stop=1;
 }else if(v.pending){
 v.pending=0;
 unsigned pad=block->key;
 {
 const bool br=browsing(slot); // KIT page, FROM keyboard: the key plays the FROM kit's own sound
 bool byHand=false;
 if(pad<24&&pressAt[pad]){unsigned now;asm volatile("%0 = CYCLES;":"=d"(now));
  if((now|1u)-pressAt[pad]<handWindow){byHand=true;handSeen[slot]=1;}
  pressAt[pad]=0;}
 if(!byHand&&pad<24)seqHits[slot][pad]=static_cast<unsigned char>(seqHits[slot][pad]+1);
 if(br)fromPad[slot]=pad;else if(byHand||!handSeen[slot])lastPad[slot]=pad;
 v.pad=pad;
 if(!br&&bank[slot]==srcPage&&isCustom(groupNo[slot])&&heldG[slot]<28){ // TO keyboard with a grabbed sound: this key takes it
  srcG[slot][pad]=heldG[slot];srcP[slot][pad]=heldP[slot];
  for(unsigned i=0;i<ControlCount;i++)padEdits[slot][kitBank[slot]][pad][i]=0;
  fixedVelocity[slot][pad]=0;heldG[slot]=255;focusTo[slot]=false;++editVersion[slot];
 }
 v.vel=v.nextVelocity;
 if(!br&&fixedVelocity[slot][pad])v.vel=fixedVelocity[slot][pad];
 lastVelocity[slot]=v.vel;
 unsigned idx=br?rowOf(browseG[slot],pad):panelRow(slot,pad);
 for(unsigned i=0;i<ControlCount;i++)p[i]=0;
 p[Attack]=0;p[ReleaseTime]=64;p[PlayMode]=OneShot;p[MonoPad]=0;
 for(unsigned i=0;i<sizeof(nordPanelFields)/sizeof(*nordPanelFields);i++)p[nordPanelFields[i]]=nordPanelValues[idx][i];
 auto& edits=padEdits[slot][kitBank[slot]][pad];
 if(!br)for(unsigned i=0;i<ControlCount;i++)if(edits[i])p[i]=edits[i]-1;
 canonical320(p);
 if(!br&&isCustom(groupNo[slot])&&srcG[slot][pad]==emptySrc){p[ToneLevel]=0;p[NoiseLevel]=0;p[Transient]=0;} // empty custom key stays silent
 v.oct=0;
 // V3: the stock playback ratio (2^27 = as recorded) to the nearest semitone, ignoring fine pitch; v.oct counts semitones.
 // A key struck as it is gives 0, the same sound as before; a transposed sequence moves the tone by its interval.
 unsigned ratio=block->step;
 if(ratio){
  static constexpr unsigned edge[13]={130396810u,138150608u,146365470u,155068814u,164289686u,174058859u,184408937u,195374463u,206992033u,219300420u,232340701u,246156398u,260793620u};
  int octs=0,semi=0;
  while(ratio>=edge[12] && octs<4){ratio>>=1;++octs;}
  while(ratio<edge[0] && octs>-4){ratio<<=1;--octs;}
  while(semi<11 && ratio>=edge[semi+1])++semi;
  v.oct=limit(octs*12+semi,-48,48);
 }
 v.stamp=++monoStamp[slot][pad];
 p[Group]=limit(p[Group],0,4);v.group=++groups[slot][p[Group]];
 v.held=1;v.repeats=p[Retrigger];v.beat=block->period?(block->period>>12)*3:44100;
 v.repeatNumber=1;v.next=v.repeats?interval320(v.beat,p[RepeatRate],1):0;
 v.rng=0x4915341u ^ (block->voice*0x9e3779b9u) ^ (slot*0x85ebca6bu);
  v.strike();
 }}
 if(block->events&OP1F_VOICE_CUT){v.stop=1;v.held=v.repeats=0;}
 if(v.held&&(block->events&OP1F_VOICE_ENDS)){
  v.held=0;if(p[PlayMode]!=OneShot){v.stop=2;v.repeats=0;}
 }
 if(v.repeats&&v.age*2>=v.next){
  unsigned late=v.age*2-v.next;--v.repeats;v.strike();v.next=interval320(v.beat,p[RepeatRate],++v.repeatNumber)-late;
 }
 if(!(v.tone|v.noise|v.click)){
  if(v.held&&p[PlayMode]==Loop)v.strike();
  else{
   if(v.repeats)v.age+=64;
   v.left=v.right=0;
   for(unsigned i=0;i<256;i++)block->out[i]=0;
   return;
  }
 }
 if((p[MonoPad]&&v.stamp!=monoStamp[slot][v.pad])||(p[Group]&&v.group!=groups[slot][p[Group]])){
  // A new hit may choke a bass voice near a waveform peak.
  // Keep the oscillator running through a four-block raised cosine.
  if(v.stop!=1 && v.stop<3)v.stop=v.age?3:1;
  v.held=v.repeats=0;
 }
 if(v.stop==1 && !v.age){
  v.tone=v.noise=v.click=v.left=v.right=0;
  for(unsigned i=0;i<256;i++)block->out[i]=0;
  return;
 }
 int t=v.tone,h=v.noise,c=v.click;
 int dyn=(int(v.vel)*v.env)>>15;
 int cut=limit(p[Cutoff]+ndShift(p[NoiseDyn],(int(v.vel)*v.ndEnv)>>15),0,127);
 int mode=limit(p[NoiseFilter],0,7);
 int rel=v.stop==2?fall[limit(p[ReleaseTime],0,127)]:0;
 int tl=limit(v.tl+rel+((v.tl*(p[ToneCurve]==7||p[ToneCurve]==1||p[ToneCurve]==6?7:p[ToneCurve]==3?22:7-p[ToneCurve]))>>4),1,32767); // the numeric DYN mode decays like mode 0 at full velocity (ND3P G08: t20 0.18 s in both)
 int nl=limit(v.nl+rel+((v.nl*(p[NoiseCurve]==6||p[NoiseCurve]==1||p[NoiseCurve]==5?6:6-p[NoiseCurve]))>>4),1,32767);
 // exponential decay with a carried remainder: small steps accumulate instead of being rounded up to 1 (which made long tails linear and too short)
 int dt=0,dh=0;
 if(v.stop!=1){int a=t*tl+v.tcar;dt=a>>15;v.tcar=a&32767;if(t<2)dt=t;dt=limit(dt,0,t);
  int b=h*nl+v.ncar;dh=b>>15;v.ncar=b&32767;if(h<2)dh=h;dh=limit(dh,0,h);
  if(!rel){ // straight-line fade and gate; a released key falls back to the exponential release
   if(v.tlin){const int c=v.tlin+v.tfrac;dt=limit(c>>8,0,t);v.tfrac=c&255;}
   if(v.nlin){const int c=v.nlin+v.nfrac;dh=limit(c>>8,0,h);v.nfrac=c&255;}
   if(v.ngate)dh=int(v.age>>6)>=v.ngate?h:0;
  }}
 int b=v.bend;{const unsigned m=mulsh<15>(b<0?0u-unsigned(b):unsigned(b),unsigned(v.retention));v.bend=(b<0)!=(v.retention<0)?-int(m):int(m);}
 unsigned step=v.inc+(v.inc>>10)*b;
 unsigned slope=(v.inc>>16)*(v.bend-b);
 int pan=limit(p[Pan],0,127),gain=limit(p[Level],0,254);
 // KEY LEVEL: the ND3P level knob is amplitude ((CC-8)/119)^2, mute below (G14 sine sweep, +-1 dB from CC20 to CC104).
 {int k=gain>8?gain-8:0;gain=div14161(unsigned(k*k*2032+7080));} // Q4: 2032 = 127*16, so quiet settings keep their steps
 // Gain staging: the voice has one output multiplier with one 16-bit limit behind it, then fade and pan. KEY LEVEL
 // 0..50 sets the pan gain. That gain is nearly full at 50, so above 50 the same square law raises the multiplier
 // instead (100 = +12.6 dB): quiet sounds get louder, sounds that already reach the limit clip.
 int trim=1613;if(gain>2032){trim=divk<2032>(trim*gain);gain=2032;}
 // Quadratic pan compensation keeps hard pans below Q1.31 and restores center gain.
 int gl=((127-pan)*gain*(128+pan))>>9,gr=(pan*gain*(255-pan))>>9;
 int velocityGain=192+int(v.vel)*int(v.vel)/256;
 velocityGain=(velocityGain*21)>>4;gl=(gl*velocityGain)>>8;gr=(gr*velocityGain)>>8;gl=limit(gl,0,65535);gr=limit(gr,0,65535);
 int drive=limit(p[Drive],0,127),ea=eqLaw(eqAtt,limit(p[EqGain],0,127)),em=(eqLaw(eqMix,limit(p[EqGain],0,127))*ea)>>12; // dry and band share the attenuation
 const int eg=eqLaw(eqTan,limit(p[EqFrequency],0,127)),ekd=em<0?65536:16384; // 1/Q in Q15
 const int e1=memoDiv(v.memo[0],1<<30,32768+mq15(eg+ekd,eg)),e2=mq15(eg,e1);
 auto ck=click323+limit(p[ClickType]-2,0,11)*1024;
 int l=v.left,r=v.right;
 int bright=limit(p[ToneFreq]+v.tilt+(((127-p[ToneFreq]-v.tilt)*p[ToneDyn]*dyn)>>14),0,127);
 int sp=limit(p[Spectra]+v.spread,0,127);
 int wi=limit(p[NordWave],1,35)-1; unsigned phaseBits=bits321[wi]; auto table=spectral+offset321[wi]+2*(sp>>5);
 int sw=sp&31, early=v.env>>7,mem=v.memTone;
 unsigned q=v.phase;
 int alpha=limit(256+bright*bright,256,16384);
  int* buf=block->out+192;
  if(t){
  int w0=(32-sw)*early,w1=(32-sw)*(256-early);
  int w2=sw*early,w3=sw*(256-early);
  // Interpolate the amount of smoothing with pitch, protecting the sub-bass range.
  int smooth=limit(int(v.inc>>5)-12400,3072,32768);
  int filtered=v.filtered;
  int level=t,loss=dt;
  if(v.age<128 && v.inc<1200000u){
   level=v.age?t>>1:0;
   loss=level-(v.age?t-dt:(t-dt)>>1);
  }
  int start=limit((level*bodyGain320(p[NordWave],v.age>>6))>>8,0,32000);
  loss=start-limit(((level-loss)*bodyGain320(p[NordWave],(v.age>>6)+1))>>8,0,32000);
  level=start;
  if(v.punch){const int n=int(v.age>>6);
   if(n<v.punchN){
    const int g0=256+v.punch*(v.punchN-n)/v.punchN,g1=256+v.punch*(v.punchN-n-1)/v.punchN;
    const int a=limit((level*g0)>>8,0,65535);loss=a-limit(((level-loss)*g1)>>8,0,65535);level=a;
   }
  }
  bool clean=wi==0||wi==6; // A1 and t1: the ND3P t1 is a pure sine too
  if(wi>=18&&wi<=24){int mix=limit((55-int(p[NotePitch]&127))*12,0,256);alpha=limit(alpha-((alpha*mix>>8)*shape[0]>>8),96,16384);smooth=limit(smooth-((smooth*mix>>8)*shape[1]>>8),512,32768);}
  bool interp=phaseBits>=22 && v.inc<1800000;
  bool bankMode=wi>=29&&wi<=31;
  bool fmMode=wi>=8&&wi<=11;
  bool ringMode=wi==7||wi==32||wi==33;
  if(ringMode)alpha=16384;
  unsigned fmI=0,fmStepM=0;
  if(fmMode){
   int bf=limit(p[ToneFreq]+(((127-p[ToneFreq])*p[ToneDyn]*dyn)>>14),0,127);
   unsigned e=fmEdge[bf];                                  // edge in phase units/16
   {static constexpr short gF8[10]={256,256,346,410,300,253,240,246,312,216};static constexpr short gS8[10]={40,56,96,159,230,247,254,257,257,248};
    int fi=0;while(fi<8&&bf>=hbF[fi+1])++fi;int ff=memoDiv(v.memo[1],(bf-hbF[fi])<<8,hbF[fi+1]-hbF[fi]);int gf=gF8[fi]+(((gF8[fi+1]-gF8[fi])*ff)>>8);
    e=mulsh<8>(e,unsigned(gf));
    {int pn=p[NotePitch]&127;if(pn<60){static constexpr unsigned char fk[4]={FK1,FK2,FK3,FK4};int x=-((60-pn)*fk[wi-8]/10);e=(unsigned)(((unsigned long long)e*(unsigned)(cymPow[x&63]>>(-(x>>6))))>>10);}} // FM bandwidth follows the note: Nord F1 cut-off ~ f0^0.6 below note 60 (G11)
    if(fmMode){int S=limit(int(p[Spectra]),0,127);int si=0;while(si<8&&S>=hbS[si+1])++si;int sf=memoDiv(v.memo[2],(S-hbS[si])<<8,hbS[si+1]-hbS[si]);int gs=wi>=9?256:gS8[si]+(((gS8[si+1]-gS8[si])*sf)>>8); /* FM2 keeps one frequency deviation across Spectra */e=(unsigned)(((unsigned long long)e*gs)>>8);}}
   unsigned inc12=v.inc*12u;
   unsigned rq=fmRatio[limit(p[Spectra],0,127)];    // modulator/carrier ratio, Q10
   if(wi==8&&p[Spectra]<40){int ee=p[Spectra]*4+(p[Spectra]*2>>4);int q2=ee>>6,r2=ee&63;rq=(57u*((unsigned)cymPow[r2]<<q2))>>10;}
   rq=rq<16?16:rq;
   unsigned fm12=((inc12>>14)*rq>>8)|1;
   unsigned I16=quotient((e>>8)<<4,fm12);                  // index*16
   fmI=limit(int(I16),0,6400);
   fmStepM=mul10u(inc12,rq);
   alpha=16384;
  }
  static constexpr signed char hbRow[36]={-1,0,1,2,15,4,-1,-1,-1,-1,-1,-1,-1,5,6,7,8,9,-1,-1,-1,-1,-1,-1,-1,10,11,12,-1,-1,-1,-1,13,14,-1,-1};static constexpr signed char hmIdx[36]={-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,0,1,2,3,4,13,5,6,7,14,8,-1,15,10,11,12,-1,-1,-1,-1,-1,-1,-1}; const int mm=hmIdx[wi];const int hr=mm>=0?-1:hbRow[wi];bool bankA=DIAG_A&&hr>=0&&!fmMode&&!bankMode&&!ringMode;
  int hA[18],hB2[18];int nh=0,nh2=0;unsigned hrho=1024;bool amHit=false;
  if(false){}
  else if(bankA){
   if(!v.age)v.bph[0]=0;
   unsigned inc60=(notePitchStep(60)>>14)*2731;
   static unsigned invI60=0;if(!invI60)invI60=(unsigned)((1ull<<40)/inc60);int rQ8=pitchQ8(invI60,v.inc);
   int pf=p[ToneFreq];int dynB=(divk<189>((int(v.vel)+62)*127)*isq((unsigned)v.env<<15))>>15;int F=limit(pf+(((127-pf)*p[ToneDyn]*dynB)>>14),0,127);int fi=0;while(fi<8&&F>=hbF[fi+1])++fi;int ff=memoDiv(v.memo[3],(F-hbF[fi])<<8,hbF[fi+1]-hbF[fi]);
   int S=limit(int(p[Spectra]),0,127);
   // V486: the harmonic levels depend only on filter position, Spectra, wave and pitch. Unchanged since the last block: take them again.
   const unsigned amK=unsigned(F)|(unsigned(S)<<8)|(unsigned(hr)<<16)|(1u<<24);
   if(v.amKey==amK&&v.amRq==unsigned(rQ8)){
    amHit=true;hrho=v.amRho;nh=v.amN;nh2=v.amN2;
    for(int i=0;i<16;i++){hA[i]=i<nh?v.amH[i]:0;hB2[i]=i<nh2?v.amB[i]:0;}
   }else{
   v.amKey=amK;v.amRq=unsigned(rQ8);const bool hi=rQ8>1100;
   const int cut=hbCut(F,rQ8);
int si2=0;while(si2<8&&S>=hbS[si2+1])++si2;
   int e=hbE[si2]+memoDiv(v.memo[4],(hbE[si2+1]-hbE[si2])*(S-hbS[si2]),hbS[si2+1]-hbS[si2]);
   const bool pulse=hr==4,pairA=hr<=2||hr==15;
   if(pairA){const int i=S>>3,f=S&7,b=S>=120?7:8;e=hbRatioA[i]+(i<16?(hbRatioA[i+1]-hbRatioA[i])*f/b:0);if(S==127)e=192;}
   int qq=e>>6,rr=e&63;hrho=qq<0?(unsigned)cymPow[rr]>>(-qq):(unsigned)cymPow[rr]<<qq;
   int r2Q8=(int)mul10u(unsigned(rQ8),unsigned(hrho));
   static constexpr short lg[16]={0,256,406,512,594,662,719,768,812,850,886,918,947,975,1000,1024};
   for(int n=1;n<=16;n++){
    int b8=hbB[hr][n-1];if(pulse){const int i=S>>2,f=S&3;b8=hbPulse[i][n-1]+(((hbPulse[i+1][n-1]-hbPulse[i][n-1])*f)>>2);}
    if(b8<=-700){hA[n-1]=0;hB2[n-1]=0;continue;}
    int x8=n*rQ8;
    if(x8<=19500){int a=dbq(b8+hbLp(lg[n-1]-cut)+hbRoll(x8));a=a*5/8*hbKA[hr]>>8;if(pulse){const int i=S>>3,f=S&7;a=a*((hbPulseG[i]+(((hbPulseG[i+1<17?i+1:16]-hbPulseG[i])*f)>>3)))>>7;}hA[n-1]=a;if(a>0)nh=n;}else hA[n-1]=0;
    int y8=n*r2Q8;
    if(y8<=19500&&!pulse){int a=dbq(b8+hbLp(lg[n-1]+e*4-cut)+hbRoll(y8)+(hr==15&&hrho<1024?hbHp(n*int(mul10u(256u,hrho))):0));a=a*5/8*hbKA[hr]>>8;hB2[n-1]=a;if(a>0)nh2=n;}else hB2[n-1]=0;
   }
   }
  }
  static constexpr signed char mdMap[7]={0,1,2,3,4,5,6}; /* ND3P display map: D1-D3,D5 use their own recordings; D4,D6 use the closest bank until recorded */
  int wD=(wi>=18&&wi<=24)?mdMap[wi-18]:wi==7?7:(wi>=13&&wi<=17)?wi-5:wi==12?13:-1;
  if(mm>=0&&wD<0)wD=0; /* measured waves use hm* tables; wD only has to be a valid bank */
  bool bankD=DIAG_D&&(wD>=0&&!fmMode&&!bankMode&&!bankA&&!ringMode);
  int(&dA)[16]=scr.dA;unsigned(&dR)[16]=scr.dR;int(&dI)[16]=scr.dI;int nd=0;
  if(bankD){
   int w=wD;
   unsigned inc60=(notePitchStep(60)>>14)*2731;
   static unsigned invI60=0;if(!invI60)invI60=(unsigned)((1ull<<40)/inc60);int rQ8=pitchQ8(invI60,v.inc);
   int pf=p[ToneFreq];int dynB=(divk<189>((int(v.vel)+62)*127)*isq((unsigned)v.env<<15))>>15;int F=limit(pf+(((127-pf)*p[ToneDyn]*dynB)>>14),0,127);int fi=0;while(fi<8&&F>=hbF[fi+1])++fi;int ff=memoDiv(v.memo[3],(F-hbF[fi])<<8,hbF[fi+1]-hbF[fi]);
   dA[0]=(1024*5/8*mdK[w])>>8;dR[0]=1024;dI[0]=0;nd=1;
   {int S=limit(int(p[Spectra]),0,127);int key=S+1+((mm>=0?32+mm:w)<<8);
    if((int)v.ndc!=key){
     int e=((S-64)*2146)>>10;int qq=e>>6,rr=e&63;unsigned sc=qq<0?(unsigned)cymPow[rr]>>(-qq):(unsigned)cymPow[rr]<<qq;
     int si2=0;while(si2<8&&S>=hbS[si2+1])++si2;int sf2=memoDiv(v.memo[8],(S-hbS[si2])<<8,hbS[si2+1]-hbS[si2]);
     int alQ=mdAl[w][si2]+(((mdAl[w][si2+1]-mdAl[w][si2])*sf2)>>8),beQ=mdBe[w][si2]+(((mdBe[w][si2+1]-mdBe[w][si2])*sf2)>>8);
     if(mm>=0){const int i=S>>3,f=S&7,st=i<15?8:7;for(int k=0;k<hmN[mm];k++){const int a=hmR[mm][k][i],b=hmR[mm][k][i+1];v.dRc[k]=unsigned(a+div87((b-a)*f,st))<<1;}}
     else for(int k=0;k<mdN[w];k++){
      unsigned r;
      if(mdW[w]){int L=mdL[w][k];int ex=alQ+((beQ*(L*11))>>10);int e2=(L*ex)>>10;int q2=e2>>6,r2=e2&63;r=q2<0?(unsigned)cymPow[r2]>>(-q2):(unsigned)cymPow[r2]<<q2;}
      else r=mul10u(mdR[w][k],sc);
      v.dRc[k]=r;
     }
     v.ndc=key;
    }}
   if(mm>=0){
    const int S=limit(int(p[Spectra]),0,127),i=S>>3,f=S&7,st=i<15?8:7,K=mm<5?mdK[8+mm]:hmK[mm-5];
    dA[0]=(1024*5/8*K)>>8;
    for(int k=0;k<hmN[mm];k++){
     const unsigned r=v.dRc[k];const unsigned x8=mul10u(unsigned(rQ8),r);if(x8>19500||x8<8)continue; /* the product stays under 2^32 */
     const int a0=hmA[mm][k][i],b0=hmA[mm][k][i+1];int d8=a0+div87((b0-a0)*f,st);
     if(mm==13){ /* d1: Tone Freq follows the ten-position ND3P curves of the same partial */
      static constexpr unsigned char km[2][8]={{0,1,2,3,4,5,6,7},{0,1,1,2,2,3,4,5}};const int t=mm==13?0:4,j=km[mm-13][k];
      const short*c=mdA[t][j];int cur=c[fi]+(((c[fi+1]-c[fi])*ff)>>8);const int ref=c[4]>-560?(c[4]+c[5])>>1:c[5];
      if(c[4]<=-560&&fi==4)cur=F>=64?c[5]:c[5]-(64-F)*64; /* a partial that opens between knots 56 and 72 is fully open at the recorded setting, 64 */
      if(cur<=-556)continue;
      d8+=cur-ref;
     }else d8+=F<28?hmF[mm][k][0]+divk<28>((hmF[mm][k][1]-hmF[mm][k][0])*F):F<64?divk<36>(hmF[mm][k][1]*(64-F)):divk<63>(hmF[mm][k][2]*(F-64));
     if(d8<=-440)continue;
     const int a=dbq(d8)*5/8*K>>8;
     if(a<=3)continue;
     dA[nd]=a;
     dR[nd]=r;
     dI[nd]=k+1;
     nd++;
    }
   }else
   for(int k=0;k<mdN[w];k++){
    unsigned r=v.dRc[k];
    if(mul10u(unsigned(rQ8),r)>19500)continue;
    int d8=mdA[w][k][fi]+(((mdA[w][k][fi+1]-mdA[w][k][fi])*ff)>>8);
    if(d8<=-560)continue;
    int a=dbq(d8);a=a*5/8*mdK[w]>>8;if(a<=3)continue;
    dA[nd]=a;dR[nd]=r;dI[nd]=k+1;nd++;
   }
  }
  int(&dP)[16]=scr.dP;
  if(bankD){ // amplitude of every mode ramps from its previous block value to the new one: no steps at block boundaries
   unsigned seen=0; // one bit a mode: clearing a byte array went through the byte-by-byte memset
   for(int k=1;k<nd;k++){seen|=1u<<dI[k];dP[k]=(DIAG_RAMP&&v.age)?v.dAp[dI[k]]:dA[k];}
   for(int m=1;m<=(mm>=0?hmN[mm]:mdN[wD])&&nd<15;m++)if(DIAG_RAMP&&!(seen>>m&1u)&&v.dAp[m]>0&&v.age){dA[nd]=0;dR[nd]=v.dRc[m-1];dI[nd]=m;dP[nd]=v.dAp[m];nd++;}
   clear16(v.dAp);
   for(int k=1;k<nd;k++)v.dAp[dI[k]]=dA[k];
  }
  int(&bankTmp)[64]=scr.bankTmp;
  if(bankMode){
   int wb=wi-29;
   int mul=limit((v.bankRatio*(1024+b))>>10,1,16000);
   if(wb<2){
    int par[5];const int S=limit(sp,0,127),T=limit(bright,0,127);
    for(int k=0;k<5;k++){
     int a=S<64?sqLaw[0][k]+(sqLaw[1][k]-sqLaw[0][k])*S/64:sqLaw[1][k]+divk<63>((sqLaw[2][k]-sqLaw[1][k])*(S-64));
     int d=T<64?(sqLaw[3][k]-sqLaw[1][k])*(64-T)/64:divk<63>((sqLaw[4][k]-sqLaw[1][k])*(T-64));
     par[k]=a+d;
    }
    int cf[2][4];
    for(int f=0;f<2;f++){
     int c=limit(par[2*f],0,271),i=c>>4,r=c&15;
     const int g=(sqTan[i]+(((sqTan[i+1]-sqTan[i])*r)>>4))<<2,k=limit(par[2*f+1],12600,32767); // Q14
     const int a1=(1<<28)/(16384+mq14(g+k,g)),a2=mq14(a1,g);
     cf[f][0]=a1;cf[f][1]=a2;cf[f][2]=mq14(a2,g);cf[f][3]=k;
    }
    const int lv=par[4],gn=lv<0?(int)cymPow[lv&63]>>(-(lv>>6)):(int)cymPow[lv&63]<<(lv>>6);
    unsigned inc[6],ph[6];
    for(int k=0;k<6;k++){inc[k]=((sqInc[wb][k]>>13)*unsigned(mul))<<3;ph[k]=v.bph[k];}
    int*z=v.hp[0];
    // Six squares first, then one pass per filter section (V467): the sections only feed forward, so this is the same
    // arithmetic on the same samples as one loop that ran all four sections at every sample.
    for(int i=0;i<64;i++){
     int n=0;for(int k=0;k<6;k++){n+=(int)ph[k]>>31;ph[k]+=inc[k];}
     bankTmp[i]=(2*n+6)<<16;
    }
    if(m32>0){sqFast(bankTmp,cf[0],z[0],z[1],true);sqFast(bankTmp,cf[0],z[2],z[3],true);sqFast(bankTmp,cf[1],z[4],z[5],false);sqFast(bankTmp,cf[1],z[6],z[7],false);}
    else{sqSection<true>(bankTmp,cf[0],z[0],z[1]);sqSection<true>(bankTmp,cf[0],z[2],z[3]);sqSection<false>(bankTmp,cf[1],z[4],z[5]);sqSection<false>(bankTmp,cf[1],z[6],z[7]);}
    for(int i=0;i<64;i++)bankTmp[i]=mq12(bankTmp[i],gn); // gn is Q10
    for(int k=0;k<6;k++)v.bph[k]=ph[k];
   }else{
    const int S=limit(sp,0,127)+(sp>=127),n=S>>3,f=S&7;
    const unsigned ratio=n<16?c3Ratio[n]+((c3Ratio[n+1]-c3Ratio[n])*f>>3):c3Ratio[16];
    const unsigned swing=(4700u*(unsigned)(limit(bright,0,127)*limit(bright,0,127))>>12)*97392u; // Hz -> phase increment
    for(int i=0;i<64;i++)bankTmp[i]=0;
    for(int k=0;k<3;k++){
     const unsigned inc=((c3Car[k]>>13)*unsigned(mul))<<3;
     const unsigned long long fm=((unsigned long long)inc*ratio)>>10;
     const unsigned incm=(unsigned)fm;
     // index in radians = swing/modulator; idx turns a sine sample (+-16383) into a phase offset
     const unsigned idx=(unsigned)(((unsigned long long)swing*41724u)/(fm|1u));
     unsigned pc=v.bph[k],pm=v.bph[3+k];
     fmOne(bankTmp,pm,pc,inc,incm,idx);
     v.bph[k]=pc+inc*64u;v.bph[3+k]=pm+incm*64u;
    }
   }
  }
  if(bankA&&hrho==1024&&hr!=4&&(hr<=2||hr==15)){for(int i=0;i<16;i++){const int a=i<nh?hA[i]:0,c=i<nh2?hB2[i]:0;hA[i]=a+c;hB2[i]=0;}if(nh2>nh)nh=nh2;nh2=0;}
  if(bankA){int am=0;for(int i=0;i<nh;i++)if(hA[i]>am)am=hA[i];for(int i=0;i<nh2;i++)if(hB2[i]>am)am=hB2[i];int th=am<128?3:am>>8;while(nh>1&&hA[nh-1]<=th)--nh;while(nh2>0&&hB2[nh2-1]<=th)--nh2;}
  if(bankA){
   if(!amHit){v.amRho=hrho;v.amN=(unsigned char)nh;v.amN2=(unsigned char)nh2;for(int i=0;i<16;i++){v.amH[i]=short(i<nh?hA[i]:0);v.amB[i]=short(i<nh2?hB2[i]:0);}for(int i=0;i<16;i++)if(v.amH[i]!=(i<nh?hA[i]:0)||v.amB[i]!=(i<nh2?hB2[i]:0))v.amKey=0;}
  }
  int pA[18],pB[18];
  if(bankA){ // harmonic amplitudes ramp from the previous block's value (no steps at block boundaries)
   int na=nh,nb=nh2;
   for(int n=0;n<16;n++){pA[n]=(DIAG_RAMP&&v.age)?v.hp[0][n]:(n<na?hA[n]:0);pB[n]=(DIAG_RAMP&&v.age)?v.hp[1][n]:(n<nb?hB2[n]:0);}
   pA[16]=pA[17]=pB[16]=pB[17]=0;
   for(int n=na;n<16;n++)hA[n]=0;
   for(int n=nb;n<16;n++)hB2[n]=0;
   for(int n=15;n>=na;n--)if(pA[n]>0){nh=n+1;break;}
   for(int n=15;n>=nb;n--)if(pB[n]>0){nh2=n+1;break;}
   for(int n=0;n<16;n++){v.hp[0][n]=n<nh?hA[n]:0;v.hp[1][n]=n<nh2?hB2[n]:0;}
  }
  const bool direct=bankMode||bankA||bankD;
  unsigned(&mI)[16]=scr.mI;int(&mS)[16]=scr.mS;unsigned hI=0;int hS=0;
  if(bankD){for(int k=1;k<nd;k++){mI[k]=mul10u(step*12u,dR[k]);mS[k]=(int)mul10s((int)(slope*12u),(int)dR[k]);}}
  if(bankA){hI=mul10u(step*12u,unsigned(hrho));hS=(int)mul10s((int)(slope*12u),(int)hrho);}
  int(&vTmp)[64]=scr.vTmp;
  if(bankD){
   acc1p<true>(vTmp,q*12u,step*12u,slope*12u,int(unsigned(dA[0])<<10),0);
   dA[nd]=0;mI[nd]=0;mS[nd]=0;dI[nd]=0;
   {PartialSum&ps=scr.ps;ps.clear();
    for(int k=1;k<nd;k++)ps.put(v.bph[dI[k]]+mI[k],mI[k]+(unsigned)mS[k],(unsigned)mS[k],dP[k],dA[k],true);
    ps.run(vTmp);}
   for(int k=1;k<nd;k++)v.bph[dI[k]]+=mI[k]*64u+(unsigned)mS[k]*2016u;
  }
  if(bankA){
   for(int i=0;i<64;i++)vTmp[i]=0;
   PartialSum&ps=scr.ps;ps.clear();
   {unsigned ph=q,st=step,sl=slope;
    for(int n=1;n<=nh;n++)ps.put(ph*12u*n,st*12u*n,sl*12u*n,pA[n-1],hA[n-1],false);}
   {unsigned P0=v.bph[0];
    for(int n=1;n<=nh2;n++)ps.put((P0+hI)*n,(hI+(unsigned)hS)*n,(unsigned)hS*n,pB[n-1],hB2[n-1],false);
    v.bph[0]=P0+hI*64u+(unsigned)hS*2016u;}
   ps.run(vTmp);
  }
  // The oscillator sample is made by one short loop per oscillator kind, then shaped by a common loop: same numbers
  // as one loop that tested the kind at every sample.
  if(direct){
   if(bankMode){const int g=wi<31?SQGAIN:FMGAIN;levelRunK<false>(buf,bankTmp,g,mem,alpha,level,loss);}
   else levelRunK<true>(buf,vTmp,181,mem,alpha,level,loss);
  }else{
   unsigned ph=q,st=step;
   if(ringMode){ // T2, R1, R2 as measured on the ND3P (G17): plain partials, Spectra moves a ratio r
    static constexpr unsigned short rTab[17]={484,573,685,812,994,1183,1406,1674,2047,2436,2896,3442,4215,5012,5960,7087,8428}; // r, Q10
    const int S=limit(int(p[Spectra]),0,127)+(int(p[Spectra])>=127),n=S>>3,f=S&7;
    const unsigned r=n<16?rTab[n]+((unsigned(rTab[n+1]-rTab[n])*f)>>3):rTab[16];
    const unsigned inc=st*12u,ds=slope*12u,pc=ph*12u,ir=mul10u(inc,r);
    for(int i=0;i<64;i++)bankTmp[i]=0;
    if(wi==7){ // T2: fundamental plus one partial at r that dies 1.67 times as fast
     const int fq=limit(int(p[ToneFreq]),0,127),mix=fq<=28?0:fq<64?divk<36>(1479*(fq-28)):1479+divk<63>(5170*(fq-64)); // ND3P G32: Tone Freq mixes T2's second oscillator in
     const int g=int(v.bph[7]),a2=ir<0x7a000000u?(mix*g)>>15:0;
     acc2(bankTmp,pc,inc,ds,3216,v.bph[6],ir,mul10s(int(ds),int(r)),a2);
     if(t)v.bph[7]=unsigned(g-int((unsigned(g)*quotient(unsigned(limit(dt,0,t))*21845u,unsigned(t)))>>15));
     for(int i=0;i<64;i++)vTmp[i]=bankTmp[i]>>14;
    }else{ // R1, R2: fixed partials c, each with sidebands at c-r and c+r
     static constexpr unsigned short rc[2][6]={{1024,1516,2345,3399,5220,7677},{1024,2047,4094,8188,13306,0}};
     static constexpr short ra[2][6]={{2718,2718,2718,2718,2311,2311},{1356,1238,1400,1077,592,0}}; // near-equal sources; the low-pass below shapes them
     const int w=wi-32;
     for(int k=0;k<6;k+=2){
      unsigned i0=k?mul10u(inc,rc[w][k]):inc,i1=mul10u(inc,rc[w][k+1]);
      const int d0=mul10s(int(ds),rc[w][k]),d1=mul10s(int(ds),rc[w][k+1]);
      const unsigned p0=k?v.bph[k]:pc,p1=v.bph[k+1];
      acc2(bankTmp,p0,i0,d0,i0<0x7a000000u?ra[w][k]:0,p1,i1,d1,i1<0x7a000000u?ra[w][k+1]:0);
      if(k)v.bph[k]=p0+i0*64u+unsigned(d0)*2016u;
      v.bph[k+1]=p1+i1*64u+unsigned(d1)*2016u;
     }
     unsigned pm=v.bph[6];
     const int dep=w?15:13; // ring depth 1.875 / 1.625
     const int fq=limit(int(p[ToneFreq]),0,127),tf=limit(fq-64,0,63),kl=fq>=64?5890+((tf*26877)>>6):fq<28?RK0+divk<28>((RK28-RK0)*fq):RK28+divk<36>((5890-RK28)*(fq-28)); // ND3P G32: Tone Freq is a low-pass on the ring waves over its whole range
     int s1=int(v.bph[8]),s2=int(v.bph[9]);
     for(int i=0;i<64;i++){
      const int m=16384+((sine[pm>>21]*dep)>>3),x=((bankTmp[i]>>14)*m)>>14;pm+=ir;
      s1+=(((x-s1)*kl)>>15);s2+=(((s1-s2)*kl)>>15);vTmp[i]=s2; // two one-poles at 1.39 kHz, fixed pitch at middle Tone Freq, as on the ND3P
     }
     v.bph[8]=unsigned(s1);v.bph[9]=unsigned(s2);
    }
    v.bph[6]+=ir*64u+unsigned(mul10s(int(ds),int(r)))*2016u;
   }else if(wi>=9&&wi<=11){ // FM2-4: several FM pairs side by side (fitted to the ND3P Spectra sweeps)
    for(int i=0;i<64;i++)bankTmp[i]=0;
    const unsigned depth=fmI*1304u,incm=fmStepM+(fmStepM>>10)*b,inc=(st+slope*32u)*12u,pc=ph*12u;
    if(wi==9){ // three pairs, modulators ratio*(1 and 1+-0.88%), carriers detuned +-0.6%
     const unsigned dm=(incm>>10)*9u,dc=(inc>>10)*6u,off=v.bph[0];
     fmOne(bankTmp,v.mph,pc,inc,incm,depth);
     fmOne(bankTmp,v.bph[1],pc+off,inc+dc,incm+dm,depth);
     fmOne(bankTmp,v.bph[2],pc-off,inc-dc,incm-dm,depth);
     v.bph[0]=off+dc*64u;v.bph[1]+=(incm+dm)*64u;v.bph[2]+=(incm-dm)*64u;
     for(int i=0;i<64;i++)vTmp[i]=(bankTmp[i]*273)>>10; // level matched to the ND3P (the beating pairs average lower)
    }else if(wi==10){ // F3: three equal pairs at 0.535, 1, 1.436; index goes as 1/ratio (ND3P Spectra sweep)
     const unsigned d=depth>>6,lo=(inc>>10)*548u,lom=(incm>>10)*548u,hi=(inc>>10)*1470u,him=(incm>>10)*1470u;
     fmOne(bankTmp,v.mph,pc,inc,incm,d*66u);
     fmOne(bankTmp,v.bph[1],v.bph[0],lo,lom,d*123u);
     fmOne(bankTmp,v.bph[2],v.bph[3],hi,him,d*46u);
     v.bph[0]+=lo*64u;v.bph[1]+=lom*64u;v.bph[3]+=hi*64u;v.bph[2]+=him*64u;
     for(int i=0;i<64;i++)vTmp[i]=(bankTmp[i]*198)>>10;
    }else{ // F4: one carrier, two modulators (full ratio, and a weaker one at half), as the ND3P partials show
     const unsigned ia=(depth>>6)*67u,ib=(depth>>6)*22u,half=incm>>1;
     unsigned c=pc,pm=v.mph,p2=v.bph[1]+434000000u; // half-modulator start phase 0.635 rad
     for(int i=0;i<64;i++){
      const unsigned off=unsigned(sine[pm>>21])*ia+unsigned(sine[p2>>21])*ib;
      vTmp[i]=(sine[(c+off)>>21]*100)>>8;c+=inc;pm+=incm;p2+=half;
     }
     v.bph[1]+=half*64u;
    }
    v.mph+=incm*64u;
   }else if(fmMode){
    unsigned qm=v.mph;const unsigned depth=fmI*1304u,qs=fmStepM+(fmStepM>>10)*b;
    for(int i=0;i<64;i++){const unsigned off=unsigned(sine[qm>>21])*depth;vTmp[i]=sine[(ph*12u+off)>>21]*35>>6;qm+=qs;ph+=st;st+=slope;}
    v.mph=qm;
   }else{
    if(clean)for(int i=0;i<64;i++){
     const unsigned phase=ph*12u+(wi==6?3019898880u:0u); // t1 start phase measured from the ND3P recording
     const int j=phase>>21;
     int z=sine[j];z+=((sine[(j+1)&2047]-z)*int((phase>>10)&2047))>>11;
     vTmp[i]=z*5>>3;ph+=st;st+=slope;
    }
    else if(interp)for(int i=0;i<64;i++){
     auto a=table+10*(ph>>phaseBits);auto next=table+10*((ph+(1u<<phaseBits))>>phaseBits);
     int x=(a[0]*w0+a[1]*w1+a[2]*w2+a[3]*w3)>>13;const int z=(next[0]*w0+next[1]*w1+next[2]*w2+next[3]*w3)>>13;
     x+=((z-x)*int((ph>>(phaseBits-8))&255))>>8;vTmp[i]=x;ph+=st;st+=slope;
    }
    else for(int i=0;i<64;i++){auto a=table+10*(ph>>phaseBits);vTmp[i]=(a[0]*w0+a[1]*w1+a[2]*w2+a[3]*w3)>>13;ph+=st;st+=slope;}
    smoothLevel(buf,vTmp,filtered,smooth,mem,alpha,level,loss);
   }
   if(fmMode||ringMode)levelRun<true>(buf,vTmp,mem,alpha,level,loss);
  }
  q+=step*64u+slope*2016u;step+=slope*64u;
  v.filtered=filtered;
 }else for(int i=0;i<64;i++)buf[i]=0;
  const bool settled=v.age>=1024&&!v.repeats&&!v.pending&&v.attackGain>=32768&&em<=0&&!(drive&&p[DriveType]); /* nothing after it may boost */bool noiseOver=false,toneOver=false;
 if(t&&t<4096&&settled){int i=0;while(i<64&&unsigned(buf[i]+2)<=4u)++i;if(i<64)v.faintTone=0;else if(++v.faintTone>=8)toneOver=true;}else v.faintTone=0;
 if(h){
  int level=limit(h*bodyGain320(36+mode,v.age>>6)>>8,0,32000);
  int loss=level-limit((h-dh)*bodyGain320(36+mode,(v.age>>6)+1)>>8,0,32000);
  int(&t)[64]=scr.noise;
  const int sh=mode?12:18; // filtered noise is carried 64x larger through the sections
  v.rng=quick>0?(mode?noiseFill_q<12>(t,v.rng):noiseFill_q<18>(t,v.rng)):(mode?noiseFill_old<12>(t,v.rng):noiseFill_old<18>(t,v.rng));
  bool fold=false;int foldGain=0;
  if(mode){
   const int res=limit(int(p[Resonance]),0,127),kq=nzKnot(nzRes[0],nzRes[1],nzRes[2],nzRes[3],nzRes[4],res);
   const short*g=nzGain[mode];
   int lv=nzKnot(g[0],g[1],g[2],g[3],g[4],res);
   int type[3],cf[3],kk[3],ns=1; // type: 0 low-pass, 1 high-pass, 2 band-pass
   const int f0=eqLaw(nzCut,cut);
   cf[0]=f0;kk[0]=kq;type[0]=mode==3?1:mode==2?2:0;
   if(mode==2){ns=2;type[1]=0;cf[1]=250;kk[1]=23000;}
   else if(mode>=4&&mode<=6){ns=2;const int d=nzKnot(nzSplit[0],nzSplit[1],nzSplit[2],nzSplit[3],nzSplit[4],res);
     // G24: with resonance the BAND 12 peak sits above the law near the top
     const int up=mode==5&&cut>96&&res>32?(cut<=112?(cut-96)*20/16:20-limit(cut-112,0,15)*12/15)*limit(res-32,0,32)/32:0;cf[0]=f0-d+up;cf[1]=f0+d+up;kk[1]=kq;type[0]=mode==4?0:1;type[1]=mode==6?1:0;}
   else if(mode==7){
    ns=3;int i=cut>>4,r=cut&15,d=i==7?15:16;int par[7];
    for(int n=0;n<7;n++){const int w=(nzHi[i+1][n]-nzHi[i][n])*r;par[n]=nzHi[i][n]+(d==15?divk<15>(w):w/16);}
    const int sharp=nzKnot(16,32,64,128,192,res); // resonance raises the Q of the high-pass, 1x..12x
    type[0]=1;cf[0]=par[0];kk[0]=memoDiv(v.memo[9],par[1]*16,sharp);type[1]=2;cf[1]=par[2];kk[1]=par[3];type[2]=0;cf[2]=par[4];kk[2]=par[5];
    lv+=par[6];
    if(res>32)nzRing(res,cut,eqLaw(nzCut,cut),cf,kk,lv);
   }
   for(int sec=0;sec<ns;sec++){
    int c=limit(cf[sec],-384,271),down=0;while(c<0){c+=64;down++;}
    const int i=c>>4,r=c&15;
    const int gg=((sqTan[i]+(((sqTan[i+1]-sqTan[i])*r)>>4))<<2)>>down,k=limit(kk[sec],400,48000); // Q14
    const int a1=memoDiv(v.memo[5+sec],1<<28,16384+mq14(gg+k,gg)),a2=mq14(a1,gg),a3=mq14(a2,gg),ty=type[sec];
    if(ty==0){if(quick>0)nzRun<0>(t,v.nz+2*sec,a1,a2,a3,k);else nzRun_old<0>(t,v.nz+2*sec,a1,a2,a3,k);}else if(ty==1){if(quick>0)nzRun<1>(t,v.nz+2*sec,a1,a2,a3,k);else nzRun_old<1>(t,v.nz+2*sec,a1,a2,a3,k);}else nzRun_old<2>(t,v.nz+2*sec,a1,a2,a3,k);
   }
   // BAND 12 near the top of the cut-off knob (G24): the ND3P is up to 8 dB quieter; 1/64 octave at cut 88,96,104,112,120,127
   if(mode==5&&cut>88){static constexpr int trim[6]={0,9,16,30,54,86};const int c=cut-88,i=c>>3>4?4:c>>3;lv-=trim[i]+(trim[i+1]-trim[i])*(c-8*i)/8;}
   if(mode==3&&cut>96)lv-=limit(cut-96,0,16)*22/16;
   const int gn=lv<0?(int)cymPow[lv&63]>>(-(lv>>6)):(int)cymPow[lv&63]<<(lv>>6); // Q10
   const int gm=(gn*NZK)>>8;
   if(m32>0&&(unsigned)gm<=65535u){const int g=int((unsigned)gm<<15);
     if(settled){for(int i=0;i<64;i++)t[i]=mht(t[i]&~15,g);}else{fold=true;foldGain=g;}} // unsettled: applied in noiseAdd below
    else if((unsigned)gm<=65535u)for(int i=0;i<64;i++)t[i]=loop12(t[i]>>4,gm);else for(int i=0;i<64;i++)t[i]=mq12(t[i]>>4,gm);
  }
  // A layer that has stayed under about -84 dB of full scale for 8 blocks is over: its envelope is zeroed, so its
  // oscillator or noise filters no longer run, even while the other layer still rings.
  int top=0;
  if(settled)top=quick>0?noiseAddQ<true,false>(buf,t,level,loss,0):noiseAdd<true,false>(buf,t,level,loss,0);
  else if(fold){if(quick>0)noiseAddQ<false,true>(buf,t,level,loss,foldGain);else noiseAdd<false,true>(buf,t,level,loss,foldGain);}
  else if(quick>0)noiseAddQ<false,false>(buf,t,level,loss,0);else noiseAdd<false,false>(buf,t,level,loss,0);
  if(top<=2&&settled){if(++v.faintNoise>=8)noiseOver=true;}else v.faintNoise=0;
 }
  if(c){
   int down=limit(64-p[ReleaseTime],0,64);
  int fade=(down*down*(down+16))>>6;
  int endClick=c-((c*fade)>>15);
  v.click=endClick;
  auto style=adjust[44+limit(p[ClickType]-2,0,11)];
  int clickAlpha=limit(96+int(v.vel)+style[0],24,256),clickAir=style[1];
  const bool lastClick=v.age==960;
  // One short loop per job, so that no sample pays for another click type's tests. Same numbers as one combined loop.
  int(&tmp)[64]=scr.click;const int ct=p[ClickType],base=int(v.age)-32,i0=limit(-base,0,64);
  if(ct==3||ct==4){
   for(int i=0;i<64;i++){
    const int pos=base+i;int sample=pos<0?0:ck[pos],s1=pos<1?0:ck[pos-1];
    if(ct==3)sample=(sample-(s1*48>>6))*48>>6;
    else{const int s2=pos<2?0:ck[pos-2];sample=(sample-(s1*2*64>>6)+(s2*64*64>>12))*8>>6;}
    tmp[i]=sample;}
  }else{
   for(int i=0;i<i0;i++)tmp[i]=0;
   for(int i=i0;i<64;i++)tmp[i]=ck[base+i];
  }
  if(ct<3){ // noise-burst types keep the shaped table; the deterministic types 3-11 are measured ND3P click waveforms used as-is
   for(int i=i0;i<64&&base+i<8;i++)tmp[i]=(tmp[i]*(base+i))>>3;
   v.clickSmooth=quick>0?clickShape_q(tmp,v.clickSmooth,clickAlpha,clickAir):clickShape_old(tmp,v.clickSmooth,clickAlpha,clickAir);
  }
  // floor(sample*gain/16384) without the slow 64-bit multiply; |sample| < 131072
  // Nord types 3-11 (stored 5..13) start downward on the ND3P (G22); the tables are upright, so the gain is negative
  const int g0=ct>=5?-c:c,g1=ct>=5?-endClick:endClick;
  if(!lastClick){const int step=g0-g1;int fall=0;
   if(m32>0)for(int i=0;i<64;i++){buf[i]+=mht(tmp[i]<<13,(g0-(fall>>6))<<4);fall+=step;}
   else for(int i=0;i<64;i++){buf[i]+=mq14(g0-(fall>>6),tmp[i]);fall+=step;}}
  else for(int i=0;i<64;i++)buf[i]+=mq14(g0-(((g0-g1)*i)>>6),tmp[i])*(63-i)>>6;
 }
  int attackGain=v.attackGain;
  bool finish=v.stop==1 || (t==dt && h==dh && (!c || v.age>=960)) || (v.repeats && (v.age+64)*2>=v.next);
 static constexpr unsigned short shape[]={32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32743,32671,32552,32388,32182,31933,31644,31317,30953,30553,30120,29654,29158,28633,28080,27501,26898,26272,25624,24958,24273,23571,22855,22125,21383,20631,19871,19103,18330,17553,16774,15994,15215,14438,13665,12897,12137,11385,10643,9913,9197,8495,7810,7144,6496,5870,5267,4688,4135,3610,3114,2648,2215,1815,1451,1124,835,586,380,216,97,25,0,0,88,368,808,1408,2144,3024,4016,5120,6312,7600,8952,10368,11824,13328,14848,16384,17912,19440,20936,22400,23808,25168,26448,27648,28744,29744,30616,31360,31952,32400,32672,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768,32768};
 static constexpr unsigned short choke[]={32768,32767,32763,32757,32748,32737,32723,32707,32688,32667,32644,32618,32589,32558,32525,32489,32451,32410,32367,32321,32273,32223,32170,32115,32057,31997,31935,31870,31803,31733,31662,31588,31511,31432,31352,31268,31183,31095,31005,30913,30819,30722,30623,30522,30419,30314,30207,30097,29986,29872,29757,29639,29519,29398,29274,29148,29021,28892,28760,28627,28492,28355,28216,28076,27934,27789,27644,27496,27347,27196,27044,26890,26734,26577,26418,26258,26096,25932,25768,25602,25434,25265,25095,24923,24750,24576,24401,24224,24046,23867,23687,23506,23323,23140,22956,22770,22584,22397,22208,22019,21829,21639,21447,21255,21061,20868,20673,20478,20282,20086,19889,19692,19494,19295,19096,18897,18698,18498,18297,18097,17896,17695,17493,17292,17090,16889,16687,16485,16283,16081,15879,15678,15476,15275,15073,14872,14671,14471,14270,14070,13871,13672,13473,13274,13076,12879,12682,12486,12290,12095,11900,11707,11513,11321,11129,10939,10749,10560,10371,10184,9998,9812,9628,9445,9262,9081,8901,8722,8544,8367,8192,8018,7845,7673,7503,7334,7166,7000,6836,6672,6510,6350,6191,6034,5878,5724,5572,5421,5272,5124,4979,4834,4692,4552,4413,4276,4141,4008,3876,3747,3620,3494,3370,3249,3129,3011,2896,2782,2671,2561,2454,2349,2246,2145,2046,1949,1855,1763,1673,1585,1500,1416,1336,1257,1180,1106,1035,965,898,833,771,711,653,598,545,495,447,401,358,317,279,243,210,179,150,124,101,80,61,45,31,20,11,5,1,0};
 static constexpr unsigned short finishFade[]={32768,32746,32682,32574,32423,32231,31996,31721,31405,31050,30656,30225,29758,29256,28720,28153,27555,26928,26274,25594,24891,24167,23423,22661,21884,21094,20292,19481,18663,17840,17014,16188,15363,14542,13727,12919,12122,11337,10565,9810,9072,8353,7656,6981,6331,5707,5110,4541,4002,3494,3018,2575,2165,1790,1450,1144,875,642,445,284,159,70,18,0,27934,27772,27575,27343,27076,26776,26443,26079,25684,25261,24809,24331,23829,23302,22753,22184,21596,20991,20371,19736,19089,18432,17766,17093,16416,15734,15051,14368,13687,13009,12336,11669,11010,10361,9723,9098,8486,7889,7308,6745,6200,5674,5168,4684,4221,3781,3364,2971,2602,2257,1937,1642,1372,1126,906,711,540,393,270,171,95,42,10,0,16283,16071,15840,15590,15323,15039,14739,14424,14095,13754,13402,13038,12666,12285,11897,11503,11103,10700,10295,9887,9479,9071,8665,8261,7860,7463,7072,6686,6308,5936,5573,5219,4874,4540,4215,3902,3601,3311,3033,2768,2515,2275,2048,1834,1633,1445,1269,1107,957,819,693,580,478,387,307,237,177,127,86,54,29,13,3,0,4692,4549,4402,4252,4100,3946,3790,3634,3477,3321,3165,3010,2857,2706,2557,2411,2268,2128,1992,1860,1732,1609,1490,1376,1266,1162,1063,969,880,796,718,644,576,512,453,399,349,304,263,226,192,163,136,113,93,76,61,48,37,28,21,16,11,8,5,3,2,1,0,0,0,0,0,0};
 int part=oldFade>=3?oldFade-3:0;
 auto edge=finish?finishFade+64*part:v.stop>=3?choke+64*(v.stop-3):shape+(v.age?0:128);
 int type=p[DriveType],eq=v.eq,eq2=v.eq2;
 int period329=1+((drive*drive*16+8192)>>14);
 // ND3P G28: DIST type 3 stops changing half way (amounts 64, 96 and 127 sound the same)
 unsigned rate329=(127-(drive<DRV3MAX?drive:DRV3MAX))*54000u+256u;
 int wet329=limit(drive*2,0,DRV3WET);
 static constexpr short cq[9]={0,33,69,112,139,155,173,173,173}; // Nord DRIVE type 1: y=x+c*x^2 even-harmonic term fitted on Study B
 const bool drv1=drive&&type==1;
 int c2=0,dsc=0,dcomp=0;
 if(drv1){int di=drive>>4,df=drive&15;c2=cq[di]+(((di<7?cq[di+1]:cq[8])-cq[di])*df>>4);dsc=drive*(128+drive)>>8;dcomp=driveComp[drive];}
 // The EQ runs as its own pass, so its state stays in registers.
 if(em){if(m32>0){const int k[7]={e1<<16,e2<<16,eg<<16,ea,int((unsigned)em<<16),65535,-65535};eqFast(buf,k,eq,eq2);}
  else{const int k[7]={e1,e2,eg,ea,em,65535,-65535};eqRun(buf,k,eq,eq2);}}
 // Drive, limiter and attack run as separate passes, so a sound pays only for the stages it uses (same numbers).
 const bool driven=drive&&type;
 if(driven&&drv1){
  if(quick>0){if(!em)drive1_q<true>(buf,c2,dsc,dcomp);else drive1_q<false>(buf,c2,dsc,dcomp);}
  else if(!em)drive1_old<true>(buf,c2,dsc,dcomp);else drive1_old<false>(buf,c2,dsc,dcomp);
 }else if(driven){
  if(!em){if(quick>0)clip16_q(buf);else clip16_old(buf);}
  if(type==2)for(int i=0;i<64;i++){
   if(v.count329<=0){v.hold329=buf[i];v.count329=period329;}
   --v.count329;buf[i]=v.hold329;
  }else if(type==3)for(int i=0;i<64;i++){
   const int y=buf[i],carrier=sine[((v.age+i)*rate329>>16)&2047];
   const int mod=((y>>2)*carrier)>>12;
   buf[i]=y+(((mod-y)*wet329)>>8);
  }else for(int i=0;i<64;i++){
   int y=buf[i];const int xs=y>>2,sq=(xs*xs)>>11;
   y+=(sq*c2*25)>>10; /* same value as (sq*c2*400)>>14, which overflowed on loud input and flipped the sign */
   y+=y*dsc>>6;
   buf[i]=y;
  }
 }
 // Reserve headroom before the final gain. Compress peaks continuously. Samples within +-16384 pass untouched.
 if(blockPeak(buf)>16384)for(int i=0;i<64;i++){
  int y=buf[i];
  if(unsigned(y+16384)<=32768u)continue;
  if(!driven)y=limit(y,-65535,65535);
  const int in=y<0?-y:y;
  int excess=in-16384;
  int mag=16384+(excess>>1);
  if(excess>12288)mag=22528+((excess-12288)>>3);
  if(excess>45056)mag=26624+((excess-45056)>>8);
  buf[i]=y<0?-mag:mag;
 }
 if(attackGain<32768)for(int i=0;i<64&&attackGain<32768;i++){
  buf[i]=buf[i]*attackGain>>15;attackGain=limit(attackGain+v.attackInc,0,32768);
 }
 // x1.575: the 1.125 trim of earlier builds times a 1.4 (+2.9 dB) global level raise requested by the owner
 trim=(trim*1447)>>10; // V2: +3 dB (x1.413) requested by the owner
 if(((blockPeak(buf)*trim)>>10)>23170){kneeBlock(buf,trim);trim=1024;}
  if(edge==shape)outStage<true>(buf,edge,block->out,trim,gl,gr,l,r,v.hist+((v.age>>6)&7)*64);
  else outStage<false>(buf,edge,block->out,trim,gl,gr,l,r,v.hist+((v.age>>6)&7)*64);
  v.gainL=gl;v.gainR=gr;
  v.eq=eq;v.eq2=eq2;v.attackGain=attackGain;
 v.phase=q;v.memTone=mem;
 v.left=l;v.right=r;v.age+=64;v.tone-=dt;v.noise-=dh;
 if(toneOver)v.tone=0;
 if(noiseOver)v.noise=0;
 if(v.stop>=3 && ++v.stop==7)v.stop=1;
 if(v.stop==1)v.tone=v.noise=0;
 if(v.age>=1024||v.stop==1)v.click=0;
 v.env=v.env*32100>>15;
 v.ndEnv=v.ndEnv*NDT>>15; // the noise filter's own, slower envelope
}
struct Track {unsigned age,weight,cost,last,stamp;bool drop;unsigned part;int fromL,fromR;unsigned pad,quiet,lag,phase,turn;int step;bool carry,hold;};
// Overload safety and voice dropping. A dropped voice (the sixth strike, or the quietest tails when the measured
// load is over shedLimit) is not synthesised any more: its last output glides to zero over one block (1.45 ms).
// Each voice's render is timed with the processor's cycle counter.
static constexpr unsigned shedLimit=320000; // the OP-1 has 580,000 cycles a block and drops a pack above 90% of it
static inline unsigned cycleCount(){
#if defined(__bfin__)
 unsigned c;asm volatile("%0 = CYCLES;":"=d"(c));return c;
#else
 return 0;
#endif
}
static Track tracked[8][8];
static constexpr unsigned quietWait=16,fadeBlocks=32; // end of a tail too quiet to hear
static constexpr unsigned voiceMost=5; // for drum and melodic kits alike
static Track*live[voiceMost]; // every row with an age is in here (at most voiceMost of them)
static unsigned serial;
// The hard limit: never more than voiceMost voices synthesised in one block, over all slots. Only voiceMost rows hold
// an age at any time, and a voice that was silent starts synthesising one block (1.45 ms) after its strike, so the
// number synthesised in a block can only fall while the block runs, whatever order the voices come in.
static void shedCheck(unsigned now){
 unsigned total=0,count=0;
 for(Track*p:live){if(!p)continue;
  const Track&r=*p;
  if(r.age&&now-r.stamp<=1200000u){total+=r.cost;++count;} // sounding, and rendered in the last two blocks
 }
 while(total>shedLimit&&count>1){ // quietest tail first; a voice just struck only if the load stays far over
  Track*pick=nullptr;unsigned least=1000000u;
  for(Track*p:live){if(!p)continue;
   Track&r=*p;
   if(r.age&&now-r.stamp<=1200000u&&r.weight<least){least=r.weight;pick=&r;}
  }
  if(!pick){
   if(total<=shedLimit+shedLimit/8)return;
   unsigned oldest=~0u;
   for(Track*p:live){if(!p)continue;
    Track&r=*p;
    if(r.age&&r.cost&&now-r.stamp<=1200000u&&r.age<oldest){oldest=r.age;pick=&r;}
   }
   if(!pick)return;
  }
  total-=pick->cost;--count;pick->age=0;pick->drop=true;pick->carry=true;
 }
}
// The dropped voice (its pad or its slot taken by a new hit): no synthesis. Its own last waveform is carried on by
// repeating the stretch that matches the end best, and faded out over eight blocks (about 12 ms, smooth step), so the
// waveform never stops dead. A voice too young for that, or already fading, glides from its last sample.
static unsigned mismatch(const short*h,unsigned end,unsigned lag,unsigned best){
 unsigned sum=0;
 for(unsigned k=1;k<128&&sum<best;k+=16){const int d=h[(end-k)&511]-h[(end-k-lag)&511];sum+=d<0?-d:d;}
 return sum;
}
static unsigned dropVoice(const Op1fDrumVoiceBlock*b,B2&v,Track&t){
 // A voice taken by a new hit renders one more real block of itself, faded to zero (1.45 ms), as a voice that is
 // struck again does. The new hit waits one block, so no more than voiceMost voices are synthesised in a block.
 if(!t.carry){
  if(t.part){for(unsigned i=0;i<256;i++)b->out[i]=0;return 0;}
  t.part=1;v.stop=1;v.pending=v.held=v.repeats=0;
  runVoice(b);
  v.left=v.right=0;v.tone=v.noise=v.click=0;
  return 1;
 }
 if(t.part==0){
  t.fromL=v.left;t.fromR=v.right;t.lag=0;
  const unsigned end=((v.age>>6)&7)*64,have=v.age<512u?v.age:512u;
  if(have>=256&&t.quiet<quietWait&&(v.left||v.right)){
   const unsigned most=have-64<448u?have-64:448u;unsigned best=~0u,at=128;
   for(unsigned lag=128;lag<=most;lag+=16){const unsigned m=mismatch(v.hist,end,lag,best);if(m<best){best=m;at=lag;}}
   for(unsigned lag=at>135?at-8:128,to=at+8<most?at+8:most;lag<=to;lag+=2){const unsigned m=mismatch(v.hist,end,lag,best);if(m<best){best=m;at=lag;}}
   t.lag=at;t.phase=0;t.step=v.hist[(end-1)&511]-v.hist[(end-1-at)&511];t.turn=t.step;
  }
  v.stop=1;v.pending=v.held=v.repeats=0;v.tone=v.noise=v.click=0;
 }
 const unsigned blocks=t.lag?8:4;
 if(t.part>=blocks||(!t.fromL&&!t.fromR)){v.left=v.right=0;for(unsigned i=0;i<256;i++)b->out[i]=0;return 0;}
 int pl=v.left,pr=v.right;
 if(t.lag){
  const unsigned from=((v.age>>6)&7)*64-t.lag;unsigned at=t.phase;int join=int(t.turn); /* what is left of the offset that joins the loop on */const int gl=v.gainL,gr=v.gainR;
  for(int i=0;i<64;i++){
   const unsigned u=511u-(t.part*64u+i);
   const int w=int((u*u*(1536u-2u*u))>>12); // Q15, 1 down to 0
   const int y=(limit(v.hist[(from+at)&511]+join,-32768,32767)*w)>>15,L=y*gl,R=y*gr;
   join-=join>>7; /* gone in a few ms: piled up loop after loop it threw noisy tails sideways */
   b->out[4*i]=(pl>>1)+(L>>1);b->out[4*i+1]=(pr>>1)+(R>>1);b->out[4*i+2]=pl=L;b->out[4*i+3]=pr=R;
   if(++at>=t.lag){at=0;join+=t.step;}
  }
  t.phase=at;t.turn=unsigned(join);
 }else{
  const int l=t.fromL,r=t.fromR;
  for(int i=0;i<64;i++){
   const unsigned u=255u-(t.part*64u+i);
   const int w=int((u*u*(768u-2u*u))>>9); // Q15, 1 down to 0
   const int L=(l>>15)*w+(((l&32767)*w)>>15),R=(r>>15)*w+(((r&32767)*w)>>15);
   b->out[4*i]=(pl>>1)+(L>>1);b->out[4*i+1]=(pr>>1)+(R>>1);b->out[4*i+2]=pl=L;b->out[4*i+3]=pr=R;
  }
 }
 v.left=pl;v.right=pr;++t.part;
 return 1;
}
static void waitBlock(const Op1fDrumVoiceBlock*b,B2&v){
 const int l=v.left,r=v.right;int pl=l,pr=r;
 for(int i=0;i<64;i++){
  const unsigned u=63u-i;const int w=int((u*u*(192u-2u*u))>>3);
  const int L=(l>>15)*w+(((l&32767)*w)>>15),R=(r>>15)*w+(((r&32767)*w)>>15);
  b->out[4*i]=(pl>>1)+(L>>1);b->out[4*i+1]=(pr>>1)+(R>>1);b->out[4*i+2]=pl=L;b->out[4*i+3]=pr=R;
 }
 v.left=v.right=0;v.tone=v.noise=v.click=0;v.pending=v.held=v.repeats=0;
}
extern "C" unsigned binghi_render(const Op1fDrumVoiceBlock*) OP1F_NAMED("binghi_render");
extern "C" unsigned binghi_render(const Op1fDrumVoiceBlock* b){
 if(!b||!b->out)return 0;
 if(b->bytes<sizeof(*b)||!b->state||b->frames!=128||b->key>=24||b->voice>=8||b->slot>=8){
  for(unsigned i=0;i<b->frames*2;i++)b->out[i]=0;
  return 0;
 }
 auto &v=*static_cast<B2*>(b->state);
 auto& self=tracked[b->slot][b->voice];
 if(b->events&OP1F_VOICE_BEGINS){
  const bool sounding=self.age!=0;
  self.age=0;self.drop=false;self.hold=false;
  // One voice a pad, as each Nord Drum channel: a pad struck again replaces its own old tail and takes no other voice.
  const unsigned pad=(b->slot<<8)|b->key;
  for(Track*p:live)if(p&&p!=&self&&p->age&&p->pad==pad){p->age=0;p->drop=true;p->carry=false;self.hold=true;}
  unsigned count=0,least=~0u;Track*pick=nullptr;
  for(Track*p:live)if(p&&p->age){++count;if(!pick||p->weight<least){pick=p;least=p->weight;}}
  if(count>=voiceMost){pick->age=0;pick->drop=true;pick->carry=false;self.hold=true;}
  self.pad=pad;self.quiet=0;self.age=++serial;self.weight=~0u;self.cost=self.last=0;self.part=0;
  if(!sounding){v.tone=v.noise=v.click=0;v.left=v.right=0;self.stamp=cycleCount();}
  {Track**free=nullptr;bool in=false;for(Track*&p:live){if(p==&self)in=true;else if(!free&&(!p||!p->age))free=&p;}if(!in&&free)*free=&self;}
 }else if(self.drop)return dropVoice(b,v,self);
 else if(self.hold&&!b->events){self.hold=false;for(unsigned i=0;i<256;i++)b->out[i]=0;self.stamp=cycleCount();return 1;}
 else if(!self.age){const bool left=v.left||v.right;waitBlock(b,v);return left;} // ended: nothing left to synthesise
 const unsigned began=cycleCount();
 runVoice(b);
 // A tail that has stayed under -72 dB of full scale for 16 blocks (23 ms) keeps sounding while it fades to zero over
 // 32 blocks (46 ms, squared curve), then the voice is free. No step and no sudden stop in the waveform.
 if(self.quiet<quietWait){ // the loop leaves at the first loud sample, so a sounding voice pays almost nothing for the test
  int i=0;while(i<256&&unsigned(b->out[i]+539000)<=1078000u)++i;
  if(i<256||v.repeats||(v.held&&v.p[PlayMode]==Loop)||v.pending||v.attackGain<32768)self.quiet=0;else ++self.quiet;
 }else{
  const unsigned n=self.quiet-quietWait,r0=fadeBlocks-n,r1=r0-1;
  int g=int(r0*r0)<<11;const int step=(int(r1*r1*16)-int(r0*r0*16)); // gain per frame: Q15 with 6 extra bits
  int*o=b->out;
  for(int i=0;i<128;i++){g+=step;const int k=g>>6;o[2*i]=mq15(o[2*i],k);o[2*i+1]=mq15(o[2*i+1],k);}
  v.left=o[254];v.right=o[255];
  if(++self.quiet>=quietWait+fadeBlocks){self.age=0;v.tone=v.noise=v.click=0;v.repeats=0;v.left=v.right=0;}
 }
 const unsigned ended=cycleCount(),spent=ended-began;
 // the smaller of the last two renders, so that one interrupted or unusual block does not cost a voice; a voice
 // just struck counts its first render (held to 60000), not nothing
 self.cost=self.last?(spent<self.last?spent:self.last):(spent<60000u?spent:60000u);self.last=spent;self.stamp=ended;
 bool active=(v.pending||v.tone||v.noise||v.click||v.repeats||(v.held&&v.p[PlayMode]==Loop))&&self.quiet<quietWait+fadeBlocks;
 if(!active)self.age=0;
 self.weight=(v.pending||v.age<640?1000000u:0u)+v.tone+v.noise+v.click;
 shedCheck(ended);
 return active||v.left||v.right;
}
extern "C" void binghi_shown(unsigned, unsigned) OP1F_NAMED("binghi_shown");
extern "C" void binghi_shown(unsigned slot, unsigned flags) {
    if(shownSlot<slots && (!(flags & OP1F_SHOWN_UP)||slot!=shownSlot+OP1F_PLACE_DRUM))picking[shownSlot]=false;
    shownSlot = slot - OP1F_PLACE_DRUM;
    shownFlags = flags;
}



static void resetKey320(unsigned slot,unsigned key){
 fixedVelocity[slot][key]=0;
 for(auto& val:padEdits[slot][kitBank[slot]][key])val=0;
 if(isMonoKit(groupNo[slot]))padEdits[slot][kitBank[slot]][key][Group]=2; // a mono kit's own setting is group 1
}
static void load320(unsigned slot,int g){
 if(g!=int(groupNo[slot])){
  unsigned back=kitBank[slot]^1u;
  for(unsigned key=0;key<24;key++){
   for(auto& val:padEdits[slot][back][key])val=0;
   fixedVelocity[slot][key]=0;
  }
  if(isCustom(g))for(unsigned key=0;key<24;key++){srcG[slot][key]=emptySrc;srcP[slot][key]=0;}
  heldG[slot]=255;focusTo[slot]=false;if(isCustom(g))defaultName(slot);
  kitBank[slot]=back;groupNo[slot]=g;editAll[slot]=false;forgetPitchOver(slot);
  if(isMelodicKit(g)){ // melodic kits: edit-all starts on; mono kits share one group (one note at a time)
   editAll[slot]=true;
   if(isMonoKit(g))for(unsigned key=0;key<24;key++)padEdits[slot][back][key][Group]=2; // stored = 1+position(1)
  }
  ++editVersion[slot];
 }

}
extern "C" int binghi_input(const Op1fInput*) OP1F_NAMED("binghi_input");
extern "C" int binghi_input(const Op1fInput* input) {
    const unsigned slot = shownSlot;
    const bool own = input->mine && input->mode == 1 && slot < slots && (shownFlags & OP1F_SHOWN_UP);
    // A drum key, on DYNAMIX's own screen or on the sequencer's (mode 7): noted, never taken here.
    if((input->what==OP1F_DOWN||input->what==OP1F_DOWN_SHIFT)&&(own||input->mode==7)){
        const int k=keyPad(input->key);
        if(k>=0){
            unsigned now;asm volatile("%0 = CYCLES;":"=d"(now));
            pressAt[k]=now|1u;
            if(slot<slots){handSeen[slot]=1;if(!browsing(slot))lastPad[slot]=k;} // at once, with or without a note
        }
    }
    if (!own) return 0;
    bool down=input->what==OP1F_DOWN||input->what==OP1F_DOWN_SHIFT;
    bool shifted=input->shift||input->what==OP1F_DOWN_SHIFT;
    int key=input->key;
    if(picking[slot]){
        if(input->what==OP1F_TURN){
            int sum=fraction327[slot]+limit(input->turn,-26624,26624);
            int steps=sum/1024;
            fraction327[slot]=sum-steps*1024;
            cursor320[slot]=limit(cursor320[slot]+steps,0,int(listTotal)-1);
            return 1;
        }
        if(down && !shifted && key==55){
            picking[slot]=false;
            load320(slot,kitAt(cursor320[slot]));
            return 1;
        }
        if(down && key>=54 && key<=57){picking[slot]=false;return 1;}
    }
    if(down && key==55 && !shifted){
        cursor320[slot]=kitPos(groupNo[slot]);fraction327[slot]=0;picking[slot]=true;return 1;
    }
    // Let firmware dispatch octave and preset shortcuts.
    if(key==36 || key==37 || (shifted&&((key>=45&&key<=47)||(key>=16&&key<=20))))return 0;
    if(key==55 && !shifted)return 0;
    if(down && shifted && (key==54||key==55)){
        int g=int(kitPos(groupNo[slot]))+(key==55?1:-1);
        load320(slot,kitAt(g<0?int(listTotal)-1:g>=int(listTotal)?0:g));return 1;
    }
    if(down && key==54){
        if(editAll[slot])for(unsigned i=0;i<24;i++)resetKey320(slot,i);
        else resetKey320(slot,lastPad[slot]);
        ++editVersion[slot];return 1;
    }
    if ((input->key == clickRed || input->key == clickWhite) && input->what != OP1F_TURN) {
        if (input->what == OP1F_DOWN || input->what == OP1F_DOWN_SHIFT) {
            bank[slot] = (bank[slot] + (input->key == clickRed ? 1u : pageCount - 1u)) % pageCount;
            ++editVersion[slot];
        }
        return 1;
    }
    if (bank[slot] == srcPage && input->what == OP1F_TURN && input->key < 4) {
        if (isCustom(groupNo[slot])) {
            const int steps = input->turn / 1024;
            if (steps) {
                if (input->key == 0) { int f=limit(int(browseG[slot]) + steps, 0, 27); if(f==26)f=steps>0?27:25; browseG[slot] = static_cast<unsigned char>(f); } // other FROM kit
                else if (input->key == 1) {                               // yellow left: empty the selected CUSTOM key (shift: the whole CUSTOM kit)
                    if (steps < 0) {
                        if (input->shift) { for (unsigned k = 0; k < 24; ++k) { srcG[slot][k] = emptySrc; srcP[slot][k] = 0; resetKey320(slot,k); } }
                        else { const unsigned k = lastPad[slot]; srcG[slot][k] = emptySrc; srcP[slot][k] = 0; resetKey320(slot,k); }
                        heldG[slot] = 255; ++editVersion[slot];
                    }
                }
                else if (input->key == 2) focusTo[slot] = steps > 0;      // grey: FROM keyboard (left) or TO keyboard (right)
                else if (input->key == 3) {                               // red: right = grab the last FROM key (from either keyboard), left = let go
                    if (steps > 0) { heldG[slot] = browseG[slot]; heldP[slot] = static_cast<unsigned char>(fromPad[slot]); focusTo[slot] = true; }
                    else if (steps < 0) { heldG[slot] = 255; focusTo[slot] = false; }
                }
            }
        }
        return 1;
    }
    if (input->what != OP1F_TURN || input->key >= 4) return 0;
    if (bank[slot] == mixPage && input->key == redEncoder) {
        if (input->turn / 1024) {
            if(!input->shift){
                const int base=fixedVelocity[slot][lastPad[slot]];
                const int next=limit(base+input->turn/1024,0,127);
                // edit-all: every key gets the same absolute lock, derived from the selected key
                if(editAll[slot])for(unsigned i=0;i<24;i++)fixedVelocity[slot][i]=static_cast<unsigned char>(next);
                else fixedVelocity[slot][lastPad[slot]]=static_cast<unsigned char>(next);
            }else editAll[slot] = input->turn > 0;
            ++editVersion[slot];
        }
        return 1;
    }
    const unsigned pad = lastPad[slot];
    const auto& control = encoderControl(bank[slot],input->key,input->shift != 0);
    if (!controlAvailable(slot,pad,control.id)) return 1;
    int steps = input->turn / 1024;
    if (control.id == NotePitch && editAll[slot] && isMelodicKit(groupNo[slot])) { // the whole kit stops where its first key meets an end, so the intervals stay
        int low = 255, high = 0;
        for (unsigned k = 0; k < KitSize; ++k) { const int at = pitchPosition(slot,k); if (at < low) low = at; if (at > high) high = at; }
        steps = limit(steps,-low,255 - high);
    }
    const bool spread = control.id == NotePitch && editAll[slot] && !isMelodicKit(groupNo[slot]);
    if (spread) { // drum kits: a pad waits at the end while the others go on; the knob stops when the last pad is there
        int low = 32767, high = -32768;
        for (unsigned k = 0; k < KitSize; ++k) {
            if (pitchMark[slot][k] != padEdits[slot][kitBank[slot]][k][NotePitch]) pitchOver[slot][k] = 0;
            if (isCustom(groupNo[slot]) && srcG[slot][k] == emptySrc) continue;
            const int at = pitchPosition(slot,k) + pitchOver[slot][k];
            if (at < low) low = at;
            if (at > high) high = at;
        }
        if (low <= high) steps = limit(steps, high > 0 ? -high : 0, low < 255 ? 255 - low : 0);
    }
    if (!steps) return 1;
    const bool decayMode = control.id == ToneCurve || control.id == NoiseCurve;
    const bool tone = control.id == ToneCurve;
    const unsigned first = editAll[slot] ? 0 : pad;
    const unsigned last = editAll[slot] ? KitSize : pad + 1;
    
    const int modeCount = decayModeCount(tone);
    const bool melodic = melodicKit(kitFor(slot));
    const int sharedPitch = control.id == NotePitch && melodic ? pitchPosition(slot,0) : -1;
    const int choiceBase = isChoice(control.id) ? panelValue(slot,pad,control) : 0; // read before any key changes
    for (unsigned key = first; key < last; ++key) {
        if (!controlAvailable(slot,key,control.id)) continue;
        auto& edits = padEdits[slot][kitBank[slot]][key];
        if (decayMode) {
            const int position = limit(decayModePosition(slot,key,control.id) + steps,0,modeCount + 50);
            const int* order = tone ? toneModeOrder : noiseModeOrder;
            edits[control.id] = static_cast<unsigned short>(1 + (position < modeCount ? order[position] : tone ? 7 : 6));
            edits[tone ? ToneSoft : NoiseSoft] = static_cast<unsigned short>(1 +
                (position < modeCount ? 0 : signedQuotient((position - modeCount) * 127 + 25,50)));
            continue;
        }
        if (control.id == NotePitch) {
            if (spread) {
                const int want = pitchPosition(slot,key) + pitchOver[slot][key] + steps, target = limit(want,0,255);
                edits[NotePitch] = static_cast<unsigned short>(1 + storedFieldValue(control, target));
                pitchOver[slot][key] = static_cast<short>(want - target);
                pitchMark[slot][key] = edits[NotePitch];
                continue;
            }
            pitchOver[slot][key] = 0;
            const int effective = melodic && editAll[slot] ? sharedPitch : pitchPosition(slot,key);
            const int offset = melodic && !editAll[slot] ? static_cast<int>(key) * 2 : 0;
            const int target = limit(effective + steps - offset,0,255);
            edits[NotePitch] = static_cast<unsigned short>(1 + storedFieldValue(control, target));
            continue;
        }
        const bool fittedVoice = usesFittedVoice(slot,key);
        if (control.id == NordWave && fittedVoice) {
            // Preserve the displayed pitch and open filter when replacing a fitted voice.
            constexpr FieldControl pitch = {NotePitch,"PITCH",255};
            edits[NotePitch] = static_cast<unsigned short>(1 + storedFieldValue(pitch,pitchPosition(slot,key)));
            if (!value(slot,key,ToneFreq)) edits[ToneFreq] = 128;
        }
        const bool fittedFrequency = control.id == ToneFreq && fittedVoice;
        // Choice controls (group, wave, ...) are absolute: edit-all sets every key to the
        // value derived from the selected key, so keys cannot stay on different choices.
        const int position = isChoice(control.id)&&editAll[slot]?choiceBase:panelValue(slot,key,control);
        const int stepped = limit(position +
            (isChoice(control.id) ? (steps > 0 ? 1 : -1) : steps),
            control.id == NordWave ? 1 : 0, control.maximum);
        const int stored = storedFieldValue(control,stepped);
        const int raw = fittedFrequency ? limit(stored,1,127) : stored;
        const bool mutedClick = value(slot,key,ClickType) < 2;
        if (control.id == ClickType && mutedClick) edits[Transient] = 1;
        if (control.id == Transient && mutedClick) edits[ClickType] = 3;
        edits[control.id] = static_cast<unsigned short>(1 + raw);
    }
    ++editVersion[slot];
    return 1;
}

extern "C" void binghi_changed(unsigned, unsigned, unsigned) OP1F_NAMED("binghi_changed");
extern "C" void binghi_changed(unsigned where, unsigned slot, unsigned how) {
    if (where == OP1F_KEEP_DRUM && slot < slots &&
        (how == OP1F_KEPT_LOADED || how == OP1F_KEPT_START || how == OP1F_KEPT_DROPPED))
        pendingLoad[slot] = true;
}

extern "C" void binghi_frame(const Op1fFrame*) OP1F_NAMED("binghi_frame");
static __attribute__((optimize("O2"))) void dxPage(const Op1fFrame* frame) {
    if (!frame->disk) serviceStorage();
    if (!pageReady) pageReady = op1f_page_stand_in(&op1f_card_dynamix, 0, nullptr);
    const unsigned slot = shownSlot;
    if (frame->page != &op1f_card_dynamix || !frame->canvas || slot >= slots || !(shownFlags & OP1F_SHOWN_UP)) return;
    const unsigned pad = lastPad[slot];
    const unsigned page = bank[slot];
    const bool shift = frame->shift != 0;
    constexpr unsigned background = OP1F_COLOUR(0, 0, 0);
    constexpr unsigned foreground = OP1F_COLOUR(255, 255, 255);
    constexpr unsigned dim = OP1F_COLOUR(94, 99, 106);
    constexpr unsigned encoderColours[] = {
        OP1F_COLOUR(119, 181, 240), OP1F_COLOUR(219, 172, 104),
        OP1F_COLOUR(199, 205, 211), OP1F_COLOUR(239, 100, 89)
    };

    dxBox(frame->canvas, 0, 0, 480, 224, background);
    dxBig=!picking[slot]&&page!=srcPage;
    if(picking[slot]){
        dxText(frame->canvas,12,12,"DYNAMIX   SELECT KIT",foreground,1);
        for(int i=0,col=0,row=0;i<int(listTotal);i++){
            int x=12+col*94,y=34+row*20; if(++row==8){row=0;++col;}
            if(cursor320[slot]==i)dxBox(frame->canvas,x-4,y-4,86,17,OP1F_COLOUR(43,83,104));
            { const unsigned id=kitAt(i); const char* label=id==customGroup?"<EMPTY>":dxNames[id];
            dxText(frame->canvas,x,y,label,i==cursor320[slot]?foreground:(id==groupNo[slot]?encoderColours[1]:dim),1); }
        }
        dxText(frame->canvas,12,199,"YELLOW=LOAD",encoderColours[1],1);
        dxText(frame->canvas,12+dxTextWidth("YELLOW=LOAD   "),199,"BLUE CANCEL",encoderColours[0],1);
        dxText(frame->canvas,468-dxTextWidth("NEW KIT CLEARS EDITS"),199,"NEW KIT CLEARS EDITS",foreground,1);
        return;
    }
    int labelX[pageCount];
    {   // page labels spread evenly over the 480 px width
        int sum = 0;
        for (unsigned i = 0; i < pageCount; ++i) sum += 11 + dxTextWidth(pageNames[i]);
        const int gap = (480 - 28 - sum) / (int(pageCount) - 1);
        int at = 14;
        for (unsigned i = 0; i < pageCount; ++i) { labelX[i] = at; at += 11 + dxTextWidth(pageNames[i]) + gap; }
    }
    for (unsigned i = 0; i < pageCount; ++i) {
        const int x = labelX[i];
        const bool current = i == page;
        { // round page marker: full circle on the current page, ring on the others
          static constexpr unsigned char disc[49]={0,90,214,253,214,90,0,90,255,255,255,255,255,90,214,255,255,255,255,255,214,253,255,255,255,255,255,253,214,255,255,255,255,255,214,90,255,255,255,255,255,90,0,90,214,253,214,90,0};
          static constexpr unsigned char ring[49]={0,90,214,253,214,90,0,90,254,143,82,143,254,90,214,143,0,0,0,143,214,253,82,0,0,0,82,253,214,143,0,0,0,143,214,90,254,143,82,143,254,90,0,90,214,253,214,90,0};
          dxCover(frame->canvas, x, 20, 7, 7, current ? disc : ring, 7, current ? foreground : dim); }
        dxText(frame->canvas, x + 11, 19, pageNames[i], current ? foreground : dim, 1);
    }
    { const bool big=dxBig; dxBig=false; // this hint keeps its size
      dxText(frame->canvas, (480 - dxTextWidth("YELLOW=KITS")) / 2, 209, "YELLOW=KITS", encoderColours[1], 1); dxBig=big; }
    if(page!=srcPage&&pad<24){
        static unsigned char counted[slots][24];static unsigned when[slots][24];
        for(int k=0;k<24;k++)if(seqHits[slot][k]!=counted[slot][k]){counted[slot][k]=seqHits[slot][k];when[slot][k]=frame->ms|1u;}
        if(when[slot][pad]&&(frame->ms|1u)-when[slot][pad]<16000u){
            const bool big=dxBig;dxBig=false;
            dxText(frame->canvas,468-dxTextWidth("SEQ."),209,"SEQ.",OP1F_COLOUR(92,214,120),1);
            dxBig=big;
        }
    }
    if (editAll[slot]) {
        // measure the text and centre it on the 480 px page
        const int editWidth = dxTextWidth("EDIT ALL KEYS ON");
        dxText(frame->canvas, (480 - editWidth) / 2, 40, "EDIT ALL KEYS ON", OP1F_COLOUR(255,73,73), 1);
    }
    if (shift) dxText(frame->canvas, 411, 40, "SHIFT", encoderColours[0], 1);

    if (page == srcPage) { // KIT page: two small keyboards, FROM a factory kit, TO the CUSTOM kit
        if (!isCustom(groupNo[slot])) {
            static constexpr const char* m1 = "THE KIT PAGE WORKS IN THE EMPTY KIT ONLY";
            static constexpr const char* m2 = "PRESS YELLOW=KITS, THEN CHOOSE EMPTY";
            dxText(frame->canvas, (480 - dxTextWidth(m1)) / 2, 100, m1, dim, 1);
            const int at = (480 - dxTextWidth(m2)) / 2; // "YELLOW=KITS" inside the sentence in yellow
            dxText(frame->canvas, at, 120, "PRESS ", dim, 1);
            dxText(frame->canvas, at + dxTextWidth("PRESS "), 120, "YELLOW=KITS", encoderColours[1], 1);
            dxText(frame->canvas, at + dxTextWidth("PRESS YELLOW=KITS"), 120, ", THEN CHOOSE EMPTY", dim, 1);
            return;
        }
        const bool to = focusTo[slot];
        const unsigned fk = fromPad[slot], g = browseG[slot];
        const unsigned blue = encoderColours[0], yellow = encoderColours[1], red = encoderColours[3];
        char num[4];
        auto digits = [&](unsigned v) { char* o = num; if (v >= 10) *o++ = char('0' + v / 10); *o++ = char('0' + v % 10); *o = 0; return num; };
        char line[72]; int n = 0;
        auto put = [&](const char* t) { while (*t) line[n++] = *t++; };
        unsigned filled = 0;
        for (unsigned k = 0; k < 24; ++k) if (srcG[slot][k] != emptySrc) filled |= 1u << k;
        const int x0 = 86;
        // FROM keyboard
        dxText(frame->canvas, x0, 46, "FROM", to ? dim : blue, 1);
        dxText(frame->canvas, x0 + 40, 46, dxNames[g], to ? dim : foreground, 1);
        dxText(frame->canvas, x0 + 308 - dxTextWidth("BLUE=OTHER KIT"), 46, "BLUE=OTHER KIT", blue, 1);
        paintKeys(frame->canvas, x0, 60, 0xFFFFFFu, to ? -1 : int(fk), blue);
        if (!to) dxBox(frame->canvas, x0, 90, 308, 2, blue);
        // TO keyboard
        dxText(frame->canvas, x0, 104, "TO", to ? yellow : dim, 1);
        dxText(frame->canvas, x0 + 40, 104, "EMPTY KIT", to ? foreground : dim, 1);
        dxText(frame->canvas, x0 + 308 - dxTextWidth("GREY: FROM/TO"), 104, "GREY: FROM/TO", dim, 1);
        paintKeys(frame->canvas, x0, 118, filled, to ? int(pad) : -1, yellow);
        if (to) dxBox(frame->canvas, x0, 148, 308, 2, yellow);
        // what the selected key is, what is held, what to do
        n = 0;
        if (!to) { put("KEY "); put(digits(fk + 1)); put(" OF "); put(dxNames[g]); }
        else if (srcG[slot][pad] == emptySrc) { put("KEY "); put(digits(pad + 1)); put(" IS EMPTY"); }
        else { put("KEY "); put(digits(pad + 1)); put(" HAS "); put(dxNames[srcG[slot][pad]]); put(" KEY "); put(digits(srcP[slot][pad] + 1)); }
        line[n] = 0;
        dxText(frame->canvas, (480 - dxTextWidth(line)) / 2, 160, line, foreground, 1);
        n = 0;
        if (heldG[slot] < 28) { put("HOLDING "); put(dxNames[heldG[slot]]); put(" KEY "); put(digits(heldP[slot] + 1)); line[n] = 0;
            dxText(frame->canvas, (480 - dxTextWidth(line)) / 2, 176, line, red, 1); }
        const char* hint = heldG[slot] < 28 ? "PRESS AN EMPTY KEY TO PUT IT THERE (REPLACES)   RED LEFT: LET GO"
                                            : "YELLOW LEFT: EMPTY THIS KEY (SHIFT: ALL)   GREY LEFT: BACK TO FROM";
        if (to) dxText(frame->canvas, (480 - dxTextWidth(hint)) / 2, 192, hint, yellow, 1);
        else { // only the "turn red ... grab" sentence is red
            const bool holding = heldG[slot] < 28;
            const char* first = holding ? "PRESS KEYS AND " : "PRESS A KEY TO HEAR IT   ";
            const char* turn = holding ? "TURN RED RIGHT TO GRAB ANOTHER" : "TURN RED RIGHT TO GRAB IT";
            const int at = (480 - dxTextWidth(first) - dxTextWidth(turn)) / 2;
            dxText(frame->canvas, at, 192, first, foreground, 1);
            dxText(frame->canvas, at + dxTextWidth(first), 192, turn, red, 1);
        }
        return;
    }
    dxCell=true;
    for (unsigned i = 0; i < 4; ++i) {
        const auto& main = pages[page][0][i];
        const auto& lower = pages[page][1][i];
        const auto& control = encoderControl(page,i,shift);
        const int column = 16 + static_cast<int>(i) * 116;
        const unsigned colour = encoderColours[i];
        const bool editKeysControl = page == mixPage && i == redEncoder;
        const bool available = editKeysControl || controlAvailable(slot,pad,control.id);
        dxText(frame->canvas, column, 88, main.name, &control == &main && available ? colour : dim, parameterTextScale);
        dxText(frame->canvas, column, 106, lower.name, &control == &lower && available ? colour : dim, parameterTextScale);
        if (editKeysControl) {
            unsigned n=fixedVelocity[slot][pad];
            char digits178[]={char('0'+n/100),char('0'+n/10%10),char('0'+n%10),0};
            const char* text=!shift?(n?digits178+(n>=100?0:n>=10?1:2):"OFF"):(editAll[slot]?"ON":"OFF");
            dxText(frame->canvas,column,158,text,colour,parameterTextScale);
            int extent=shift?(editAll[slot]?96:0):n?1+signedQuotient((n-1)*95,126):0;
            dxBox(frame->canvas,column,194,96,3,dim);
            if(extent)dxBox(frame->canvas,column,194,extent,3,colour);
        }
        if (control.id < 0) continue;
        if (!available) {
            dxText(frame->canvas,column,158,"--",dim,parameterTextScale);
            continue;
        }
        if (control.id == ToneCurve || control.id == NoiseCurve) {
            const bool tone = control.id == ToneCurve;
            constexpr const char* toneNames[] = {"EXP1","EXP2","EXP3","LIN","PUNCH","GATE","FAST"};
            constexpr const char* noiseNames[] = {"BLEND","EXP1","EXP2","EXP3","LIN","GATE"};
            const int position = decayModePosition(slot,pad,control.id);
            const int count = decayModeCount(tone);
            if (!position && usesFittedVoice(slot,pad))
                dxText(frame->canvas,column,158,"--",dim,parameterTextScale);
            else if (position < count)
                dxText(frame->canvas,column,158,(tone ? toneNames : noiseNames)[position],colour,parameterTextScale);
            else printValue(frame->canvas,column,158,position - count,colour);
            const int extent = signedQuotient(position * 96, count + 50);
            dxBox(frame->canvas, column, 194, 96, 3, dim);
            if (extent) dxBox(frame->canvas, column, 194, extent, 3, colour);
            continue;
        }
        const int raw = value(slot, pad, control.id);
        const int shown = control.id == NotePitch ? pitchPosition(slot,pad)
            : panelValue(slot,pad,control);
        if (shown < 0) {
            dxText(frame->canvas,column,158,"--",colour,parameterTextScale);
            continue;
        }
        const char* label = choiceLabel(control.id, shown);
        if (label) dxText(frame->canvas, column, 158, label, colour, parameterTextScale);
        else if (control.id == Retrigger) printValue(frame->canvas, column, 158, raw + 1, colour);
        else if (control.id == NotePitch){
            printNoteName(frame->canvas, column, 138, shown >> 1, colour);
            printValue(frame->canvas, column, 158, shown >> 1, colour, shown & 1);
        }
        else if (control.id == BendAmount)
            printValue(frame->canvas,column,158,shown - BendPanelNumeric,colour);
        else if (control.id == EqGain)
            printValue(frame->canvas, column, 158, shown - control.maximum / 2, colour);
        else if (control.id == NoiseDyn)
            printValue(frame->canvas, column, 158, shown - 9, colour);
        else if (control.id == Pan)
            printPan(frame->canvas, column, 158, shown, colour);
        else printValue(frame->canvas, column, 158, shown, colour);
        const int extent = signedQuotient(shown * 96, control.maximum);
        dxBox(frame->canvas, column, 194, 96, 3, dim);
        if (extent) dxBox(frame->canvas, column, 194, extent, 3, colour);
    }
    dxCell=false;
}
// Only the parts of the page that changed are painted. The screen is 8 x 14 tiles of 64 x 16 pixels; each tile has a
// checksum of the paint calls that touch it, per picture. A changed tile is repainted from all calls that touch it, in
// their order, cut to the tile: the same pixels as painting the whole page.
static constexpr int dxCols=8,dxRows=14,dxTiles=dxCols*dxRows;
static unsigned dxSeen[2][dxTiles];
static bool dxValid[2];
static void dxSums(unsigned*now){
    for(int i=0;i<dxTiles;i++)now[i]=2166136261u;
    for(unsigned i=0;i<dxOpCount;i++){
        const DxOp&o=dxOps[i];
        const int x0=o.x<0?0:o.x,y0=o.y<0?0:o.y,x1=o.x+o.w>480?480:o.x+o.w,y1=o.y+o.h>224?224:o.y+o.h;
        if(x0>=x1||y0>=y1)continue;
        const unsigned*w=reinterpret_cast<const unsigned*>(&o);
        unsigned h=2166136261u;
        for(unsigned k=0;k<sizeof(DxOp)/4;k++)h=(h^w[k])*16777619u;
        for(int r=y0>>4;r<=(y1-1)>>4;r++)for(int c=x0>>6;c<=(x1-1)>>6;c++)now[r*dxCols+c]=(now[r*dxCols+c]^h)*16777619u;
    }
}
static void dxPutCut(int left,int top,int right,int bottom){
    for(unsigned i=0;i<dxOpCount;i++){
        const DxOp&o=dxOps[i];
        const int x0=o.x<left?left:o.x,y0=o.y<top?top:o.y,x1=o.x+o.w>right?right:o.x+o.w,y1=o.y+o.h>bottom?bottom:o.y+o.h;
        if(x0>=x1||y0>=y1)continue;
        if(o.cover)op1f_paint_mask(dxTarget,x0,y0,x1-x0,y1-y0,o.cover+(y0-o.y)*o.stride+(x0-o.x),o.stride,o.colour);
        else op1f_paint_box(dxTarget,x0,y0,x1-x0,y1-y0,o.colour);
    }
}
// held: the picture still holds what was painted into it last time
static void dxShow(unsigned picture,bool held){
    unsigned now[dxTiles];
    dxSums(now);
    unsigned*seen=dxSeen[picture];
    if(dxSpilled||!held||!dxValid[picture]){
        for(unsigned i=0;i<dxOpCount;i++)dxPut(dxOps[i]);
    }else for(int r=0;r<dxRows;r++)for(int c=0;c<dxCols;){
        if(now[r*dxCols+c]==seen[r*dxCols+c]){++c;continue;}
        int end=c+1;while(end<dxCols&&now[r*dxCols+end]!=seen[r*dxCols+end])++end; // neighbours in one pass
        dxPutCut(c*64,r*16,end*64>480?480:end*64,r*16+16);
        c=end;
    }
    for(int i=0;i<dxTiles;i++)seen[i]=now[i];
    dxValid[picture]=!dxSpilled;
}
extern "C" void binghi_frame(const Op1fFrame* frame) {
    static bool told=false; // one line per boot: 1 passed, -1 the old loops stay
    if(quick&&!told){told=true;op1f_log(3,"binghi/dynamix.c",13,"dynamix check %d case %d",quick,quickCaseLast);}
    dxOpCount=0;dxSpilled=0;
    dxPage(frame);
    if(!dxOpCount)return; // the page is not the one shown
    const unsigned picture=op1f_frame_picture(frame)&1u;
    op1f_page_hold(&op1f_card_dynamix,0);
    dxShow(picture,op1f_frame_held(frame)!=0);
}
