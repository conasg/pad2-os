/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Linux read-only identity observation. No mount/repair/protection changes.
 * Expected identity/path must come from independent enrollment. A successful
 * report does not authorize writes or exclude other namespaces/raw writers.
 */
#define _GNU_SOURCE
#include <inttypes.h>
#include "Pad2LinuxEspContext.h"
static void refuse(const char *reason){fprintf(stderr,"ESP identity refused: %s\n",reason);exit(2);}
static uint64_t number(const char*s){char*end=NULL;errno=0;if(!*s||strspn(s,"0123456789")!=strlen(s))refuse("invalid unsigned integer");uint64_t n=strtoull(s,&end,10);if(errno||!end||*end)refuse("invalid unsigned integer");return n;}
static unsigned hexval(char c){if(c>='0'&&c<='9')return(unsigned)(c-'0');if(c>='a'&&c<='f')return(unsigned)(c-'a'+10);if(c>='A'&&c<='F')return(unsigned)(c-'A'+10);refuse("invalid GUID");return 0;}
static void guid(const char*s,uint8_t*out){uint8_t raw[16];unsigned j=0;if(strlen(s)!=36)refuse("invalid GUID");for(unsigned i=0;i<36;){if(i==8||i==13||i==18||i==23){if(s[i++]!='-')refuse("invalid GUID");continue;}if(j>=16)refuse("invalid GUID");raw[j++]=(uint8_t)((hexval(s[i])<<4)|hexval(s[i+1]));i+=2;}for(unsigned i=0;i<4;i++)out[i]=raw[3-i];out[4]=raw[5];out[5]=raw[4];out[6]=raw[7];out[7]=raw[6];memcpy(out+8,raw+8,8);}
#include "Pad2LinuxEspHealth.h"
int main(int argc,char**argv){
 if(argc!=10&&argc!=16){fprintf(stderr,"Usage: inspect-live-esp-identity PARTITION EXPECTED_SYSFS_PARENT BLOCK_BYTES LAST_LBA PARTITION_NUMBER FIRST_LBA BLOCK_COUNT DISK_GUID PARTITION_GUID [--health MOUNT_GUARD GUARD_SHA256 FAT_CHECKER CHECKER_SHA256 MOUNT_TARGET]\n");return 2;}
 if(argc==16&&strcmp(argv[10],"--health"))refuse("unknown health option");
 PAD2_ESP_IDENTITY e={0};uint64_t block=number(argv[3]),pn=number(argv[5]);if(block>UINT32_MAX||pn>UINT32_MAX)refuse("integer width");e.BlockBytes=(uint32_t)block;e.DiskLastBlock=number(argv[4]);e.PartitionNumber=(uint32_t)pn;e.FirstBlock=number(argv[6]);e.BlockCount=number(argv[7]);guid(argv[8],e.DiskGuid);guid(argv[9],e.PartitionGuid);
 if(e.BlockBytes<512||e.BlockBytes>4096||(e.BlockBytes&(e.BlockBytes-1))||!e.BlockCount||e.DiskLastBlock==UINT64_MAX)refuse("invalid expected geometry");
 PAD2_LINUX_ESP_CONTEXT context;
 Pad2LinuxEspInit(&context);
 if(!Pad2LinuxEspOpen(&context,argv[1],argv[2],&e,Pad2LinuxEspSharedObserver,argc==16)){
  fprintf(stderr,"ESP identity refused: %s\n",context.Error.Message);
  if(context.Error.GptCheck)fprintf(stderr,"GPT validation check %u failed\n",context.Error.GptCheck);
  Pad2LinuxEspClose(&context);return 2;
 }
 if(argc==16){
  PAD2_LINUX_ESP_HEALTH_CONFIG config={argv[11],argv[12],argv[13],argv[14],argv[15]};
  PAD2_LINUX_ESP_HEALTH_RESULT health;
  if(!Pad2LinuxEspHealth(&context,&config,&health)){
   if(health.ChildExitValid)fprintf(stderr,"FAT checker exit status %d\n",health.ChildExit);
   fprintf(stderr,"ESP identity refused: %s\n",context.Error.Message);
   Pad2LinuxEspClose(&context);return 2;
  }
 }
 if(!Pad2LinuxEspRevalidate(&context)){
  fprintf(stderr,"ESP identity refused: %s\n",context.Error.Message);
  Pad2LinuxEspClose(&context);return 2;
 }
 if(argc==16)printf("{\"health\":\"CLEAN_OBSERVED\",\"namespace_scope\":\"current only\",\"repairs_requested\":false,\"update_authorized\":false}\n");
 printf("{\"status\":\"IDENTITY_OBSERVATION_MATCH\",\"partition_device\":[%u,%u],\"logical_block_bytes\":%u,\"disk_sequence\":%"PRIu64",\"block_read_only\":true,\"writes_enabled\":false,\"update_authorized\":false}\n",major(context.PartitionStat.st_rdev),minor(context.PartitionStat.st_rdev),e.BlockBytes,context.DiskSequence);
 Pad2LinuxEspClose(&context);return 0;
}
