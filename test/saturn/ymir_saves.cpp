// Lists the files in a backup memory image with Ymir's own reader: ymir_saves image
#include <ymir/sys/backup_ram.hpp>
#include <cstdio>
int main(int c,char**v){ymir::bup::BackupMemory m;std::error_code e;m.LoadFrom(v[1],true,e);printf("header %d used %u of %u\n",m.IsHeaderValid(),m.GetUsedBlocks(),m.GetTotalBlocks());for(auto&f:m.List()){printf("file '%s' '%s' size %u blocks %u\n",f.header.filename.c_str(),f.header.comment.c_str(),f.size,f.numBlocks);auto x=m.Export(f.header.filename);for(size_t i=0;i<x->data.size();i++)printf("%02x%s",x->data[i],i%32==31?"\n":"");puts("");}}
