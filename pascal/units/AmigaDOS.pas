unit AmigaDOS;
interface
const
  MODE_OLDFILE   = 1005;
  MODE_NEWFILE   = 1006;
  MODE_READWRITE = 1004;

procedure DOSPutStr(const S: ShortString); external name 'bp7_amiga_dos_puts';
procedure DOSDelay(Ticks: Cardinal); external name 'bp7_amiga_dos_delay';

implementation
end.
