// ┌─ [6.S081 LAB util · find] ──────────────────────────────────────────────
// │ 题目:实现简化版 UNIX find。`find <dir> <name>`:在 dir 及其所有子目录中,
// │   递归查找文件名等于 name 的文件,把完整路径打印出来。
// │
// │ 学习目标:第一次和"文件系统"打交道——
// │   1) open/fstat 打开并查看一个文件/目录的元信息(struct stat);
// │   2) 目录本质也是"文件",里面装的是一条条 struct dirent(名字 + inode 号);
// │   3) 用 read 循环把目录项一条条读出来,就能遍历一个目录;
// │   4) 递归:遇到子目录就对它再来一遍 find。
// │
// │ 本题几乎就是"改造 ls":强烈建议先读懂 user/ls.c 再回来看本文件。
// │   ls 只列出一层目录;find 在此基础上加了"递归下钻 + 只打印匹配名字"。
// │
// │ 建议阅读顺序:
// │   ① 先读 user/ls.c(遍历一层目录的模板);
// │   ② 读本文件 fmtname():从完整路径里切出最后一段文件名,用来和 name 比较;
// │   ③ 读 find():注意两个"必须跳过"的特殊目录项 "." 和 ".."——
// │      不跳过会无限递归自己/父目录,直接爆炸;
// │   ④ 看 T_DIR 分支怎么拼出子路径并递归调用 find。
// │
// │ 关键坑:
// │   - "." 和 ".." 一定要跳过,否则死循环;
// │   - 拼路径要自己加 '/',并给字符串补 '\0' 结尾。
// └─────────────────────────────────────────────────────────────────────────

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/fs.h"   // 提供 struct dirent 和 DIRSIZ(目录项里名字的最大长度)

// 从完整路径里取出"最后一段"文件名。
// 例:path = "a/b/c" → 返回指向 "c" 的指针。
// 学习:和 ls.c 的 fmtname 思路一样,但这里不做空格填充,直接返回裸文件名,方便比较。
char*
fmtname(char *path)
{
  char *p;
  // 从字符串末尾往前找,直到遇到第一个 '/',它后面就是文件名。
  for(p = path + strlen(path); p >= path && *p != '/'; p--)
    ;
  p++;  // 跳过那个 '/',指向文件名首字符
  return p;
}

void
find(char *path, char *name)
{
  char buf[512], *p;
  int fd;
  struct dirent de;   // 一条目录项:de.name 是名字,de.inum 是 inode 号
  struct stat st;     // 文件元信息:st.type 告诉我们它是文件还是目录

  if((fd = open(path, 0)) < 0){
    fprintf(2, "find: cannot open %s\n", path);
    return;
  }
  if(fstat(fd, &st) < 0){
    fprintf(2, "find: cannot stat %s\n", path);
    close(fd);
    return;
  }

  switch(st.type){
  case T_FILE:
    // 学习:当前 path 是个文件——比较它的文件名和要找的 name,相等就打印完整路径。
    if(strcmp(fmtname(path), name) == 0)
      printf("%s\n", path);
    break;

  case T_DIR:
    // 当前 path 是目录——把它的每个目录项读出来,逐个递归处理。
    if(strlen(path) + 1 + DIRSIZ + 1 > sizeof buf){
      printf("find: path too long\n");
      break;
    }
    strcpy(buf, path);
    p = buf + strlen(buf);
    *p++ = '/';   // 学习:在目录路径后面接一个 '/',准备拼子项名字,得到 "path/子项"
    while(read(fd, &de, sizeof(de)) == sizeof(de)){
      if(de.inum == 0)
        continue;  // inum==0 表示这个目录项是空的(已删除),跳过
      // 学习:必跳过 "." (自己) 和 ".." (父目录),否则无限递归。这是本题最经典的坑。
      if(strcmp(de.name, ".") == 0 || strcmp(de.name, "..") == 0)
        continue;
      memmove(p, de.name, DIRSIZ);  // 把子项名字接到 "path/" 后面
      p[DIRSIZ] = 0;                // 补上字符串结束符
      find(buf, name);             // 递归:对 "path/子项" 再来一遍
    }
    break;
  }
  close(fd);
}

int
main(int argc, char *argv[])
{
  if(argc != 3){
    fprintf(2, "usage: find <dir> <name>\n");
    exit(1);
  }
  find(argv[1], argv[2]);
  exit(0);
}
