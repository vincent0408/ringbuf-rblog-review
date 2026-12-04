#!/usr/bin/env bash

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

BUF_TYPE="SPSC"
OBJ_NUM=16
OBJ_SIZE=16
SHM_PATH="${DIR}/x"

${DIR}/RBcreator --BufType ${BUF_TYPE} --ObjNum ${OBJ_NUM} --ObjSize ${OBJ_SIZE} --shmPath ${SHM_PATH}
${DIR}/test ${SHM_PATH}
