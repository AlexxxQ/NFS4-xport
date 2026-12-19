#include "xport.h"
#include "eaclib/psx/internal.h"

sint32 iSNDplatform3dpos(sint32 channel, sint32 pan, sint32 elevation)
{
    FUNCTION_MARKER(0x800FEE30, "NFS4.EXE");
    SoundPlatformChannel *voice = &sndpd.channels[channel];
    voice->pan = (uint16)pan;
    if (voice->state == 2)
    {
        SoundVoicePrefix *logical = &((SoundVoicePrefix *)(sndgs.voiceMemory))[channel];
        iSNDvol(channel, logical->outputVolume);
    }
    return 0;
}
