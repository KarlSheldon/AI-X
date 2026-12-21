#ifndef AMIGAOS68K_DATATYPES_EXT_H
#define AMIGAOS68K_DATATYPES_EXT_H

/* AmigaOS68k DataTypes v47.2 extensions: Modern Media, Archives & Disk Images. */
#ifndef GID_ARCHIVE
#define GID_ARCHIVE   0x61726368UL /* 'arch' */
#endif
#ifndef GID_DISKIMAGE
#define GID_DISKIMAGE 0x6469736BUL /* 'disk' */
#endif

/* Extended DiskImage attributes queried via GetDTAttrsA() (relative to DTA_Dummy 0x80001000) */
#ifndef DIDTA_DiskFormat
#define DIDTA_DiskFormat  (0x80001000UL + 0x200UL)
#define DIDTA_Filesystem  (0x80001000UL + 0x201UL)
#define DIDTA_VolumeLabel (0x80001000UL + 0x202UL)
#define DIDTA_Sectors     (0x80001000UL + 0x203UL)
#define DIDTA_SectorSize  (0x80001000UL + 0x204UL)
#define DIDTA_Partitions  (0x80001000UL + 0x205UL)
#define DIDTA_MountedDev  (0x80001000UL + 0x206UL)
#endif

/* Extended MIDI DataType attributes queried via GetDTAttrsA() (relative to DTA_Dummy 0x80001000) */
#ifndef MDTA_MidiFormat
#define MDTA_MidiFormat   (0x80001000UL + 901UL)
#define MDTA_MidiTracks   (0x80001000UL + 902UL)
#define MDTA_MidiBPM      (0x80001000UL + 903UL)
#define MDTA_MidiEvents   (0x80001000UL + 904UL)
#endif

/* Supported modern DataType base names (SYS:Devs/DataTypes/):
 * Pictures:  ilbm, png, bmp, jpeg, gif, webp, tga, pnm, qoi, ico, pdf
 * Audio:     8svx, wav, aiff, au, mp3, mp2, flac, midi (SMF 0/1/2 + RIFF-RMID)
 * Video:     anim, avi (MJPEG+PCM), mpg (MPEG-1+MP2), mp4 (H.264+MP3)
 * Archives:  zip, 7z, gzip, bzip2, xz, tar, lha, lhz, rar
 * Containers: adf, adz, hdf, iso (ISO9660+Joliet+RockRidge), bincue, diskimg
 */

#endif /* AMIGAOS68K_DATATYPES_EXT_H */
