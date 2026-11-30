/* sendmidi - one note to the cluster test.in.0 */
#include <midi/camd.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/camd.h>
struct Library *CamdBase;
int main(void)
{
    struct MidiNode *n = NULL;
    struct MidiLink *l = NULL;
    struct TagItem none[] = { { TAG_DONE, 0 } };
    struct TagItem loc[] = { { MLINK_Location, (IPTR)"test.in.0" }, { TAG_DONE, 0 } };
    CamdBase = OpenLibrary("camd.library", 36);
    if (CamdBase && (n = CreateMidiA(none))) l = AddMidiLinkA(n, MLTYPE_Sender, loc);
    if (l) { PutMidi(l, 0x903C4000); Delay(5); RemoveMidiLink(l); }
    if (n) DeleteMidi(n);
    if (CamdBase) CloseLibrary(CamdBase);
    return l ? 0 : 20;
}
