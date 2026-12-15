/* blasto.exe: starts the game; everything else lives in psx.dll and the
 * overlay DLLs. */
#include <stdlib.h>

__declspec(dllimport) int psx_main(int argc, char **argv);

int main(int argc, char **argv)
{
    return psx_main(argc, argv);
}
