#include <iostream>
#include <stdexcept>
using namespace std;


class CppArray {
private: //保護資料
    int size;
    float* data;

public:
    CppArray(int s = 5, float initvalue = 3.14) {
        size = s; //陣列長度
        data = new float[size]; //放SIZE個空間
        for (int i = 0; i < size; i++)
            data[i] = initvalue; //每個元素都是3.14
    }

    
    CppArray(const CppArray& cp2) { //拷貝
        size = cp2.size; //陣列大小複製過來
        data = new float[size]; //重開記憶體空間，不會共用
        for (int i = 0; i < size; i++)
            data[i] = cp2.data[i]; // 複製內容
    }

    
    CppArray& operator=(const CppArray& cp2) {
        if (this != &cp2) { //同物件就沒事 
            delete[] data; // 釋放記憶體
            size = cp2.size; //複製大小
            data = new float[size]; //重新配記憶體
            for (int i = 0; i < size; i++)
                data[i] = cp2.data[i]; //複製內容
        }
        return *this;
    }

    
    ~CppArray() { //解構子
        delete[] data;
    }

    
    float& operator[](int i) { //傳回第i個元素，直接修改
        if (i < 0 || i >= size)
            throw out_of_range("Index out of range"); //拋出例外
        return data[i];
    }

    
    int GetSize() const { return size; } //大小

    
    friend istream& operator>>(istream& in, CppArray& a); //允許外部函式存取私有資料
    friend ostream& operator<<(ostream& out, const CppArray& a); //允許外部函式存取私有資料
};


istream& operator>>(istream& in, CppArray& a) {
    for (int i = 0; i < a.size; i++)
        in >> a.data[i]; //輸入數值，放進a.data[i]
    return in;
}

ostream& operator<<(ostream& out, const CppArray& a) {
    for (int i = 0; i < a.size; i++)
        out << a.data[i] << " "; //輸出
    return out;
}


int main() {
    CppArray arr1(5, 3.14); //建立陣列
    cout << "size = " << arr1.GetSize() << endl;
    cout << "arr1: " << arr1 << endl;

    CppArray arr2 = arr1; //呼叫拷貝
    arr2[0] = 9.9; // 透過operator修改元素

    cout << "arr1: " << arr1 << endl;
    cout << "arr2: " << arr2 << endl;

    return 0;
}