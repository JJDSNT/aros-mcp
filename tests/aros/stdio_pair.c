/* Native stdio fixture: two DOS pipes and ordinary DOS child execution. */
#include <dos/dos.h>
#include <dos/dostags.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

static int open_pipe(BPTR *reader, BPTR *writer)
{
    char name[128];
    *writer = Open("PIPE:*", MODE_NEWFILE);
    if (!*writer || !NameFromFH(*writer, name, sizeof name)) return 0;
    *reader = Open(name, MODE_OLDFILE);
    return *reader != 0;
}

int main(int argc, char **argv)
{
    BPTR request_read = 0, request_write = 0, answer_read = 0, answer_write = 0, errors = 0;
    LONG result = RETURN_FAIL;
    int modern;

    if (argc != 2 || (strcmp(argv[1], "modern") && strcmp(argv[1], "legacy"))) return RETURN_FAIL;
    modern = !strcmp(argv[1], "modern");
    if (open_pipe(&request_read, &request_write) && open_pipe(&answer_read, &answer_write)) {
        errors = Open(modern ? "SYS:out/modern.stderr" : "SYS:out/legacy.stderr", MODE_NEWFILE);
        if (errors && SystemTags(modern ? "C:stdio_peer serve SYS:out/modern.eof" :
                                        "C:stdio_peer serve SYS:out/legacy.eof",
                                 SYS_Input, request_read, SYS_Output, answer_write, SYS_Error, errors,
                                 SYS_Asynch, TRUE, TAG_DONE) != -1) {
            /* The async shell closes its handles. The synchronous caller
             * still owns the other pipe ends. */
            request_read = answer_write = errors = 0;
            result = SystemTags(modern ? "C:stdio_peer modern" : "C:stdio_peer legacy",
                                SYS_Input, answer_read, SYS_Output, request_write,
                                SYS_Error, ErrorOutput(), TAG_DONE);
        }
    }
    if (request_write) Close(request_write);
    if (answer_read) Close(answer_read);
    if (request_read) Close(request_read);
    if (answer_write) Close(answer_write);
    if (errors) Close(errors);
    printf("%s client rc=%ld\n", argv[1], (long)result);
    return result == RETURN_OK ? RETURN_OK : RETURN_FAIL;
}
