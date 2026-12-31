#include <iostream>
#include <string>
#include <cstring>

using namespace std;

void sort(char **list, int n) {
    for (int i = n-1;i>0;i--) {
        for (int j = 0;j<i;j++) {
            if (*(*(list+j)+strlen(*(list+j))-1)>*(*(list+j+1)+strlen(*(list+j+1))-1)){
                char *temp = *(list+j);
                *(list+j) = *(list+j+1);
                *(list+j+1) = temp;
            }
        }
    }
}

int main(){
    int n,m;
    cin >> n >> m ;
    char **students = (char**)malloc(sizeof(char*)*n);
    for(int i = 0;i<n;i++){
        students[i] = (char*)malloc(sizeof(char)*(m+1));
        cin>>students[i];
    }

    sort(students,n);
    for(int i = 0;i<n;i++){
        cout<<students[i]<<"\n";
        free(students[i]);
    }
    free(students);




    return 0;
}