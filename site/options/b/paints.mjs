// The paints of the page. `theme.css` has what each one does.
export const PAINTS = [
    { id: "lilac", name: "Lilac", ground: "#efeafd", ink: "#2b1c5a" },
    { id: "butter", name: "Butter", ground: "#fbf0cb", ink: "#3d2f0a" },
    { id: "pine", name: "Pine", ground: "#12332b", ink: "#dcefe2" },
    { id: "night", name: "Night", ground: "#17162a", ink: "#e4e1f5" },
];

// Before anything is painted: the paint that was chosen in another page. Who likes the dark starts
// with a dark one.
export const early = "(()=>{let p;try{p=localStorage.getItem('blinky-paint')}catch{}" +
    "p??=matchMedia('(prefers-color-scheme: dark)').matches?'night':'lilac';document.documentElement.dataset.paint=p})()";
