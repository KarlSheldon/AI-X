unit Graphics;
interface
uses Exec;

const
  GRAPHICS_NAME = 'graphics.library';

function OpenGraphics: Pointer;

implementation

function OpenGraphics: Pointer;
begin
  OpenGraphics := OpenLibrary(GRAPHICS_NAME, 39);
end;

end.
