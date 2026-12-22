set -e
cd /devkit/sdk/git/git-smoke
/devkit/sdk/bin/git log --oneline -5
/devkit/sdk/bin/git diff --exit-code HEAD
/devkit/sdk/bin/git show HEAD:topic.txt
/devkit/sdk/bin/git show HEAD:main.txt
echo GIT_REOPEN_OK
