#pragma comment(linker, "/EXPORT:helper,@3 /MERGE:.mine=.data /INCLUDE:entry")
#pragma comment(linker, "/ALTERNATENAME:missing=helper")
#pragma section(".mine", read, write)
__declspec(allocate(".mine")) int mine = 5;
int common;
int missing(void);
int helper(void) { return mine + common; }
int entry(void) { return missing(); }
