/* Holds a link to a CAMD cluster for 10 seconds, so there is one to list. */
#include <midi/camd.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/camd.h>
#include <utility/tagitem.h>
struct Library *CamdBase;
int main(void)
{
    struct MidiNode *n = NULL;
    struct MidiLink *l = NULL;
    struct TagItem none[] = { { TAG_DONE, 0 } };
    struct TagItem loc[] = { { MLINK_Location, (IPTR)"test.in.0" }, { TAG_DONE, 0 } };
    CamdBase = OpenLibrary("camd.library", 36);
    if (CamdBase && (n = CreateMidiA(none))) l = AddMidiLinkA(n, MLTYPE_Receiver, loc);
    if (l) { Delay(500); RemoveMidiLink(l); }
    if (n) DeleteMidi(n);
    if (CamdBase) CloseLibrary(CamdBase);
    return l ? 0 : 20;
}
