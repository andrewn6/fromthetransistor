#include "../kernel/syscall.h"
#include "ulib.h"

char line[64];

int streq(char *a, char *b) {
  int i;
  i = 0;
  while (a[i] && a[i] == b[i])
      i++;
  return a[i] == b[i];
}

int main(char *arg) {
  int n;
  int i;
  int pid;
  int status;

  while (1) {
    print("$ ");
    n = read(STDIN, line, 63);
    if (n <= 0)
      return 1;
    if (line[n - 1] == '\n')
      n--;
    if (n > 0 && line[n - 1] == '\r')
      n--;
    line[n] = 0;

    // cut at the first space: line is the name, line + i is the arg
    i = 0;
    while (line[i] && line[i] != ' ')
      i++;
    if (line[i]) {
      line[i] = 0;
      i++;
    }

    if (line[0] == 0)
      continue;
    if (streq(line, "exit"))
      return 0;

    pid = fork();
    if (pid == 0) {
      execv(line, line + i);
      print("sh: not found \n");
      exit(127);
    }
    if (pid < 0) 
        print("sh: fork failed\n");
    else 
      wait(&status);
  }
  return 0;
}
