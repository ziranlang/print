import { printTable } from "./print";
import { print_table } from "./client.c";

let calls = 0;
function inspect(request: string): string {
  calls++;
  const body = JSON.parse(request);
  if (body.op !== "table" || body.title !== "Synthetic" || body.lines[0][1] !== "Sí") {
    throw new Error("Unexpected table request");
  }
  return body.preview ? '{"opened":true}' : '{"opened":false}';
}
const lines = [["1", "Sí"]];
if (
  printTable("Synthetic", [], true) ||
  !print_table(inspect, "Synthetic", lines, true) ||
  print_table(inspect, "Synthetic", lines, false) ||
  print_table(inspect, "Synthetic", [], true) ||
  print_table(inspect, "Synthetic", [["a"], ["b", "c"]], true) ||
  calls !== 2
) {
  throw new Error("Unexpected print table result");
}
console.log("Portable table request and reply passed");
