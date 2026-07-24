struct buf {
  int valid;   // has data been read from disk?
  int disk;    // does disk "own" buf?
  uint dev;
  uint blockno;
  struct sleeplock lock;
  uint refcnt;
  struct buf *prev; // LRU cache list
  struct buf *next;
  uint lastuse;     // [6.S081 LAB lock] 上次被释放(refcnt 归零)的时刻,用于挑最久未用的做淘汰
  uchar data[BSIZE];
};

