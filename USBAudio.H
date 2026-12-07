#ifndef __USB_AUDIO_H__
#define __USB_AUDIO_H__

extern volatile UINT8 AudioPending;
extern UINT8 AudioMute;
extern short AudioVolume;
extern void InitUSB_Device( void );
extern UINT8 AudioVolumePercent( void );

#endif
