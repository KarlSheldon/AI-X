unit Workbench;
interface

function WBOpenFile(const Path: ShortString): LongInt; external name 'bp7_amiga_wb_open_file';
function WBOpenDrawer(const Path: ShortString): LongInt; external name 'bp7_amiga_wb_open_drawer';

implementation
end.
