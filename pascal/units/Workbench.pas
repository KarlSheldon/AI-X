unit Workbench;
interface

function WBOpenFile(const Path: String): LongInt; external name 'bp7_amiga_wb_open_file';
function WBOpenDrawer(const Path: String): LongInt; external name 'bp7_amiga_wb_open_drawer';

implementation
end.
