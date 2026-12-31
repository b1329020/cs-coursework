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
    char **students = new char* [n];
    for(int i = 0;i<n;i++){
        students[i] = new char [m+1];
        cin>>students[i];
    }

    sort(students,n);
    for(int i = 0;i<n;i++){
        cout<<students[i]<<"\n";
        delete[] students[i];
    }
    delete[] students;




    return 0;
}